// The scripted walks for captures (MOPPE_WALK): where each starts and the
// deterministic input it drives the walker with.

#include <moppe/environment.hh>
#include <moppe/game/affordances.hh>
#include <moppe/game/boatyard.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/capture_scripts.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_company.hh>
#include <moppe/game/market_driver.hh>
#include <moppe/game/market_motion.hh>
#include <moppe/game/market_ride.hh>
#include <moppe/game/riga_reel.hh>
#include <moppe/game/school.hh>
#include <moppe/game/skiff_pilot.hh>
#include <moppe/game/staging_lane.hh>
#include <moppe/game/world_places.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/caddy_model.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/riga_walk.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

namespace moppe::game {
  namespace {
    // A look turned by `turn`, but by no more than `rate` allows in a
    // step.
    radians_t turn_within (radians_t turn,
                           radians_per_second_t rate,
                           seconds_t interval) {
      const radians_t most = std::max (0.0f * u::rad, rate * interval);
      return std::clamp (turn, -most, most);
    }

    // The look's turn toward a goal lying `leftward` and `ahead` of the
    // walker (the sine and cosine of its bearing): straight round when
    // it is behind.
    radians_t turn_toward (magnitude_t leftward, magnitude_t ahead) {
      return ahead < 0.0f ? (leftward >= 0.0f ? -1.0f : 1.0f) * u::rad
                          : -std::asin (std::clamp (
                              scalar_value (leftward), -1.0f, 1.0f)) *
                              u::rad;
    }

    using spatial::left_of;

    using spatial::moved;

    // Sample the journey that actually happened. A bend, a collision
    // or the last few steps at walking pace move the edit in time.
    void log_shore_walk (const ScriptStage& s, seconds_t t, seconds_t dt) {
      static const bool trace = environment ("MOPPE_SHORE_TRACE");
      if (!trace ||
          (t > seconds_t {} && std::floor (4 * seconds_value (t)) ==
                                 std::floor (4 * seconds_value (t - dt))))
        return;
      const auto& camera = s.session.camera ();
      const auto feet = position_value (s.session.walker ().position ());
      const auto eye = position_value (camera.position ());
      const auto look = direction_value (camera.forward ());
      std::ostringstream line;
      line << std::fixed << std::setprecision (4) << "moppe: shore trace "
           << seconds_value (t);
      for (auto v : { feet, eye, look })
        line << ' ' << v[0] << ' ' << v[1] << ' ' << v[2];
      line << ' ' << int (s.session.logic ().m_camp.resting) << '\n';
      std::cerr << line.str ();
    }

    bool taking_lane (std::string_view script) {
      return script == "market:path" || script == "market:linger";
    }

    bool at_garden (std::string_view script) {
      return script == "market:gate" || script == "market:door" ||
             script == "market:flowers" || taking_lane (script) ||
             script == "market:lookout";
    }

    const market::Neighbours* in_garden (const MarketDay& day) {
      const auto* name = environment ("MOPPE_MARKET");
      for (const auto& pair : day.neighbours)
        if (!name || !*name || name == day.name (pair.garden))
          return &pair;
      return nullptr;
    }

    SiteFrame trading_place (const ScriptStage& s,
                             const market::Neighbours& pair) {
      const market::company::Track line { pair.walk, pair.stations, {} };
      const auto q = line.at (pair.meeting);
      return { at_height (q, mov::mesh_contact (s.ground.surface (), q).height),
               line.tangent (pair.meeting) };
    }

    std::optional<market::Outing> outing (const MarketDay& day) {
      const auto* name = environment ("MOPPE_MARKET");
      return market::Outing::find (day, name ? name : "");
    }

    bool whole_round (std::string_view script) {
      return script == "market:round" || script == "market:quick";
    }

    bool from_counter (std::string_view script) {
      return script == "market:parcel" || script == "market:early" ||
             script == "market:meet" || script == "market:store";
    }

    const market::Provisions* supper_walk (const MarketDay& day) {
      const auto* name = environment ("MOPPE_MARKET");
      for (const auto& trip : day.suppers)
        if (!name || !*name || name == day.halls[trip.hall].name)
          return &trip;
      return nullptr;
    }

    const market::Hall* visit_market (const MarketDay& day,
                                      std::string_view script) {
      if (from_counter (script) || script == "market:fire") {
        const auto* trip = supper_walk (day);
        return trip ? &day.halls[trip->hall] : nullptr;
      }
      const auto* name = environment ("MOPPE_MARKET");
      for (const auto& h : day.halls) {
        if (name && *name && name != h.name)
          continue;
        if (script == "market:back" &&
            !std::ranges::any_of (day.hauls, [&] (const auto& job) {
              return job.homeward && &day.halls[job.unload.hall] == &h;
            }))
          continue;
        if (script == "market:lift" &&
            !std::ranges::any_of (day.hauls, [&] (const auto& job) {
              return &day.halls[job.load.hall] == &h;
            }))
          continue;
        if (script == "market:road" &&
            !std::ranges::any_of (day.hauls, [&] (const market::Haul& k) {
              return &day.halls[k.load.hall] == &h ||
                     &day.halls[k.unload.hall] == &h;
            }))
          continue;
        if ((script == "market:guest" || script == "market:wait") &&
            !h.bay.guest)
          continue;
        if (script == "market:greens" || script == "market:fish") {
          const bool fish = script == "market:fish";
          if (!std::ranges::any_of (day.errands, [&] (const auto& e) {
                return &day.halls[e.hall] == &h &&
                       (e.goods == market::Goods::herring) == fish;
              }))
            continue;
        }
        return &h;
      }
      return nullptr;
    }

    // Fixed observation points on an ordinary working day. Only the
    // eye is staged. People arrive whether or not a camera is there.
    void
    market_camera (const ScriptStage& s, std::string_view role, seconds_t t) {
      const auto* lens = environment ("MOPPE_WALK_CAMERA");
      if (!lens || !s.places.layout.market)
        return;
      std::string_view camera = lens;
      const auto& day = *s.places.layout.market;
      constexpr auto m = u::m;
      const auto period = s.ground.period ();
      const auto& feet = s.session.walker ().position ();
      const auto place = [&] (const SiteFrame& frame,
                              displacement_t eye,
                              displacement_t aim,
                              degrees_t angle) {
        const auto up = unit_direction (Vec3 (0, 1, 0));
        const auto offset = [&] (displacement_t p) {
          return along (frame.across (), x_of (p)) + along (up, y_of (p)) +
                 along (frame.forward, z_of (p));
        };
        s.cameras.insert (
          { .pivot = terrain::nearest_image (frame.at, feet, period),
            .eye = offset (eye),
            .target = offset (aim),
            .lens = { angle } });
      };
      if (at_garden (role)) {
        const auto* p = in_garden (day);
        if (!p)
          return;
        const auto bend = trading_place (s, *p);
        if (camera == "shelter" && p->bench) {
          const auto& b = *p->bench;
          place (b,
                 displacement (3.85f * m, 1.24f * m, 4.77f * m),
                 displacement ({}, 1.203f * m, .41f * m),
                 35.f * u::deg);
        } else if (camera == "welcome" && p->bench) {
          place (*p->bench,
                 displacement (-.16f * m, .89f * m, 4.81f * m),
                 displacement ({}, .83f * m, .79f * m),
                 34.f * u::deg);
        } else if (camera == "passing" && p->bench) {
          place (*p->bench,
                 displacement (.68f * m, 8.63f * m, 6.92f * m),
                 displacement ({}, -.18f * m, 1.65f * m),
                 46.f * u::deg);
        } else if (camera == "watch" && p->bench) {
          const auto& b = *p->bench;
          place (b,
                 displacement (-.58f * m, 1.24f * m, .26f * m),
                 displacement ({}, .99f * m, 3.55f * m),
                 39.f * u::deg);
        } else if (camera == "three" && p->bench) {
          const auto& b = *p->bench;
          place (b,
                 displacement (-3.38f * m, 1.51f * m, -2.52f * m),
                 displacement ({}, .952f * m, 1.63f * m),
                 40.f * u::deg);
        } else if (camera == "flowers")
          place (bend,
                 displacement (-4.2f * m, 1.33f * m, -.61f * m),
                 displacement ({}, .996f * m, {}),
                 35.f * u::deg);
        else if (camera == "handles")
          place (bend,
                 displacement (2.24f * m, 1.4f * m, .346f * m),
                 displacement ({}, 1.252f * m, {}),
                 32.f * u::deg);
        else if (camera == "orchard")
          place (bend,
                 displacement (7.9f * m, 2.43f * m, 6.05f * m),
                 displacement ({}, .876f * m, {}),
                 29.f * u::deg);
        else if (camera == "threshold" || camera == "loaf") {
          auto start = role == "market:door" ? p->door : p->gate;
          const auto q = plan (start.at);
          start.at =
            at_height (q, mov::mesh_contact (s.ground.surface (), q).height);
          if (camera == "loaf")
            place (start,
                   displacement (1.76f * m, 1.04f * m, 1.86f * m),
                   displacement (.46f * m, 1.09f * m, {}),
                   32.f * u::deg);
          else
            place (start,
                   displacement (-3.81f * m, 1.52f * m, 6.31f * m),
                   displacement ({}, 1.27f * m, -.32f * m),
                   34.f * u::deg);
        }
        return;
      }
      const auto* h = visit_market (day, role);
      if (!h)
        return;
      const auto& f = h->frame;
      const auto side = h->bay.side ();
      const auto top = h->bay.bench.top;
      if (camera == "vault" || camera == "gatehouse" || camera == "colonnade" ||
          camera == "street") {
        if (!h->arcade)
          return;
        const auto& row = h->arcade->bents;
        const auto& a = row.front ().frame;
        const auto& z = row.back ().frame;
        const auto& middle = row[row.size () / 2].frame;
        if (camera == "vault")
          place (a,
                 displacement (-.61f * m, 1.36f * m, 1.38f * m),
                 displacement ({}, 1.69f * m, 7.72f * m),
                 51.f * u::deg);
        else if (camera == "street")
          place (z,
                 displacement (-1.09f * m, 1.46f * m, 3.75f * m),
                 displacement ({}, 1.312f * m, -5.f * m),
                 38.f * u::deg);
        else if (camera == "gatehouse")
          place (a,
                 displacement (5.72f * m, 1.6f * m, -6.97f * m),
                 displacement ({}, 1.56f * m, 3.56f * m),
                 37.f * u::deg);
        else
          place (middle,
                 displacement (12.36f * m, 5.94f * m, -5.83f * m),
                 displacement ({}, 1.42f * m, -.76f * m),
                 46.f * u::deg);
        return;
      }
      if (camera == "cupboard" || camera == "rims" || camera == "verge") {
        const auto* trip = supper_walk (day);
        if (!trip || !trip->cupboard)
          return;
        const auto& c = trip->cupboard->shelf;
        if (camera == "rims")
          place (c,
                 displacement (-.565f * m, .372f * m, -1.32f * m),
                 displacement ({}, .139f * m, {}),
                 32.f * u::deg);
        else if (camera == "verge")
          place (c,
                 displacement (-5.25f * m, .61f * m, -2.91f * m),
                 displacement ({}, .076f * m, -.99f * m),
                 34.f * u::deg);
        else
          place (c,
                 displacement (2.31f * m, .375f * m, -1.98f * m),
                 displacement ({}, .014f * m, -.608f * m),
                 40.f * u::deg);
        return;
      }
      if (camera == "company" && role == "market:meet") {
        const auto* trip = supper_walk (day);
        if (!trip)
          return;
        const auto& logic = s.session.logic ();
        const auto& help = logic.m_hospitality;
        const auto now = bus_time (logic);
        const auto* welcome = help.last (trip->delivery);
        const auto gap = length (
          terrain::torus_offset (plan (feet), plan (trip->fire.at), period));
        // Cut on actions. Keep the ordinary walking camera and the
        // travel time of the walk between them.
        if (t < 3.64f * u::s)
          camera = "table";
        else if (logic.m_camp.resting)
          camera = "voices";
        else if (gap < 10.f * m)
          camera = "glade";
        else if (welcome && welcome->meeting &&
                 now - welcome->given < 4.25 * si::second)
          camera = "wayfarers";
        else if (help.carrying) {
          const auto who = market::keeper (
            *trip,
            help,
            now,
            period,
            [&] (plan_position_t p) {
              return mov::mesh_contact (s.ground.surface (), p).height;
            },
            feet);
          const auto near = terrain::torus_offset (
            plan (feet), plan (who.walker.position), period);
          if (length (near) < 8.6f * m)
            camera = "wayfarers";
        }
      }
      if (camera == "glade" || camera == "bowl" || camera == "woodpile" ||
          camera == "voices" || camera == "wayfarers" ||
          camera == "tablecloth") {
        const auto* trip = supper_walk (day);
        if (!trip)
          return;
        const auto& logic = s.session.logic ();
        const auto who = market::keeper (
          *trip,
          logic.m_hospitality,
          bus_time (logic),
          period,
          [&] (plan_position_t p) {
            return mov::mesh_contact (s.ground.surface (), p).height;
          });
        const auto& fire = trip->fire;
        const auto side =
          x_of (fire.local (who.stool.at, period)) > meters_t {} ? 1.f : -1.f;
        const auto hearth =
          SiteFrame { s.ground.on_ground (plan (fire.at)), fire.forward };
        if (camera == "glade")
          place (hearth,
                 displacement (-side * 4.65f * m, 1.78f * m, 4.72f * m),
                 displacement (side * .33f * m, .95f * m, -.61f * m),
                 39.f * u::deg);
        if (camera == "woodpile")
          place (hearth,
                 displacement (side * 3.86f * m, 1.58f * m, -2.91f * m),
                 displacement (side * .31f * m, .85f * m, .72f * m),
                 36.f * u::deg);
        if (camera == "voices")
          place (hearth,
                 displacement (-side * 1.99f * m, 1.326f * m, -1.02f * m),
                 displacement (side * .94f * m, .816f * m, .83f * m),
                 37.f * u::deg);
        if (camera == "tablecloth")
          place (hearth,
                 displacement (side * .625f * m, 1.47f * m, 2.58f * m),
                 displacement (side * 1.58f * m, .88f * m, .26f * m),
                 29.7f * u::deg);
        if (camera == "bowl")
          place (who.tray,
                 displacement (.138f * m, .52f * m, .89f * m),
                 displacement ({}, .061f * m, {}),
                 31.7f * u::deg);
        if (camera == "wayfarers") {
          SiteFrame pair { feet, s.session.walker ().heading () };
          place (pair,
                 displacement (-3.76f * m, 1.44f * m, -.22f * m),
                 displacement ({}, 1.09f * m, .656f * m),
                 31.f * u::deg);
        }
      }
      if (camera == "table")
        place (f,
               displacement (-side * 2.226f * m, top + .535f * m, -4.35f * m),
               displacement (side * 1.03f * m, top + .12f * m, -4.365f * m),
               43.5f * u::deg);
      if (camera == "scale")
        place (f,
               displacement (side * .17f * m, top + .772f * m, -1.92f * m),
               displacement (side * 1.39f * m, top + .194f * m, -4.56f * m),
               33.65f * u::deg);
      if (camera == "counter")
        place (f,
               displacement (side * 2.39f * m, top + .88f * m, -4.39f * m),
               displacement (-side * .42f * m, top + .21f * m, -4.7f * m),
               49.f * u::deg);
      if (camera == "arcade")
        place (f,
               displacement (
                 -side * .68f * m, top + .74f * m, h->bay.back () - .37f * m),
               displacement (side * .41f * m, top + .32f * m, -4.47f * m),
               35.f * u::deg);
      if (camera == "tail" || camera == "bed" || camera == "roadside" ||
          camera == "truck" || camera == "kerb" || camera == "rounds" ||
          camera == "court") {
        for (const auto& job : day.hauls) {
          if (&day.halls[job.load.hall] != h &&
              &day.halls[job.unload.hall] != h)
            continue;
          const auto& run = day.traffic.runs[job.run];
          const auto now = market::phase (bus_time (s.session.logic ()));
          const auto level = [&] (plan_position_t p) {
            return mov::mesh_contact (s.ground.surface (), p).height;
          };
          const auto service = market::service (day, job, now, period, level);
          const auto& truck = service.pickup;
          const SiteFrame at { truck.position,
                               spatial::level_dir (truck.forward) };
          if (camera == "court" && job.homeward) {
            const auto& home = *job.homeward;
            const bool away = now < (home.depart + home.arrive) / 2;
            const auto origin = (away ? job.unload : job.load).parking.frame;
            const auto yard = SiteFrame::at_height (origin, level (origin.at));
            place (yard,
                   displacement (-6.7f * m, 5.94f * m, -9.34f * m),
                   displacement (2.79f * m, .52f * m, -.071f * m),
                   39.5f * u::deg);
          }
          if (camera == "tail")
            place (at,
                   displacement (-3.82f * m, 1.42f * m, -4.29f * m),
                   displacement ({}, .64f * m, -2.61f * m),
                   31.55f * u::deg);
          if (camera == "bed")
            place (at,
                   displacement (.12f * m, 1.59f * m, -.73f * m),
                   displacement ({}, .55f * m, -2.73f * m),
                   50.f * u::deg);
          if (camera == "truck")
            place (at,
                   displacement (3.592f * m, 2.77f * m, -6.12f * m),
                   displacement ({}, .79f * m, .52f * m),
                   40.f * u::deg);
          if (camera == "kerb")
            place (at,
                   displacement (-9.8f * m, 4.35f * m, 1.25f * m),
                   displacement ({}, .56f * m, -3.47f * m),
                   38.f * u::deg);
          if (camera == "rounds") {
            const auto eye = displacement (-6.42f * m, 1.88f * m, -.35f * m);
            const auto target =
              service.walking ? at.local (service.walking->position, period) +
                                  displacement ({}, .97f * m, {})
                              : displacement ({}, .65f * m, {});
            place (at, eye, target, 29.f * u::deg);
          }
          if (camera == "roadside") {
            const auto* start = environment ("MOPPE_MARKET_START");
            const auto base =
              (start ? std::strtof (start, nullptr) : 0.f) * u::s;
            const auto line = job.at (run, base + 3.68f * u::s).frame;
            auto p = SiteFrame::at_height (line, level (line.at));
            place (p,
                   displacement (5.5f * m, 1.36f * m, 4.14f * m),
                   p.local (truck.position, period) +
                     displacement ({}, .48f * m, {}),
                   34.f * u::deg);
          }
        }
        return;
      }
      if (camera != "source" && camera != "laden")
        return;
      const auto now = market::phase (bus_time (s.session.logic ()));
      for (const auto& e : day.errands)
        if (&day.halls[e.hall] == h &&
            (e.goods == market::Goods::herring) == (role == "market:fish")) {
          const auto& line = e.walk.points;
          const auto level = [&] (plan_position_t p) {
            return mov::mesh_contact (s.ground.surface (), p).height;
          };
          const auto first = at_height (
            line[0],
            e.deck_length > meters_t {} ? e.deck_height : level (line[0]));
          const SiteFrame home { first,
                                 spatial::level_dir (at_height (line[1], {}) -
                                                     at_height (line[0], {})) };
          const auto p =
            market::visit (day, e, now, period, level).walker.position;
          if (camera == "source") {
            const bool pier = e.deck_length > meters_t {};
            const auto eye = displacement ((pier ? 2.16f : -3.86f) * m,
                                           1.52f * m,
                                           (pier ? 6.7f : 5.38f) * m);
            const auto to =
              home.local (p, period) + displacement ({}, .92f * m, {});
            place (home, eye, to, (pier ? 23.6f : 25.8f) * u::deg);
          } else {
            // Look along several strides to ease the turns.
            const auto past =
              market::visit (day, e, now - 2.55f * u::s, period, level);
            const auto next =
              market::visit (day, e, now + 2.55f * u::s, period, level);
            const SiteFrame at { p,
                                 spatial::level_dir (next.walker.position -
                                                     past.walker.position) };
            place (at,
                   displacement (-3.82f * m, 1.248f * m, 2.1f * m),
                   displacement ({}, 1.04f * m, .43f * m),
                   31.6f * u::deg);
          }
          break;
        }
    }

    const Harbor* visit_harbor (const PlacesPlan& places) {
      const auto* name = environment ("MOPPE_HARBOR");
      return places.market ? places.market->harbor (name ? name : "") : nullptr;
    }

    // Aim a few metres beyond the walker's perpendicular foot on the
    // trail. An open-loop list of turn times drifts on the first slope.
    plan_position_t along_trail (const SiteTrail& trail,
                                 plan_position_t at,
                                 plan_extent_t period,
                                 meters_t ahead = 3.2f * u::m,
                                 bool reverse = false) {
      const auto& path = trail.points;
      const auto point = [&] (std::size_t i) {
        return path[reverse ? path.size () - 1 - i : i];
      };
      auto foot = point (0);
      auto nearest = trail.distance;
      std::size_t next = 1;
      for (std::size_t i = 1; i < path.size (); ++i) {
        const auto step = point (i) - point (i - 1);
        const auto delta = terrain::torus_offset (point (i - 1), at, period);
        const auto t = std::clamp (
          scalar_value (dot (step, delta) / dot (step, step)), 0.f, 1.f);
        const auto gap = length (delta - step * t);
        if (gap < nearest) {
          nearest = gap;
          foot = point (i - 1) + step * t;
          next = i;
        }
      }
      for (; next < path.size (); ++next) {
        const auto step = point (next) - foot;
        const auto span = length (step);
        if (span > ahead)
          return foot + step * scalar_value (ahead / span);
        ahead -= span;
        foot = point (next);
      }
      return foot;
    }

    direction_t flat_direction (const position_t& from,
                                const position_t& to,
                                const direction_t& fallback) {
      const plan_displacement_t span = plan (to) - plan (from);
      if (length (span) <= 1e-4f * u::m)
        return fallback;
      return direction_of (displacement (
        Vec3 (meters_value (x_of (span)), 0.0f, meters_value (z_of (span)))));
    }

    struct SteerReading {
      meters_t distance {};
      magnitude_t ahead {};
    };

    // Turns `look_yaw` toward `target` and reports horizontal distance and
    // cosine alignment with the walker's heading.
    SteerReading steer_toward (const Walker& walker,
                               const position_t& target,
                               radians_per_second_t rate,
                               seconds_t interval,
                               radians_t& look_yaw) {
      const plan_displacement_t span =
        plan (target) - plan (walker.position ());
      const meters_t distance = length (span);
      if (distance <= 1e-4f * u::m)
        return { distance, 1.0f * one };
      const displacement_t toward = displacement (
        Vec3 (meters_value (x_of (span)), 0.0f, meters_value (z_of (span))));
      const direction_t heading = walker.heading ();
      const direction_t left = left_of (heading);
      const magnitude_t leftward =
        dot (displacement_value (toward), direction_value (left)) * u::m /
        distance;
      const magnitude_t ahead =
        dot (displacement_value (toward), direction_value (heading)) * u::m /
        distance;
      look_yaw = turn_within (turn_toward (leftward, ahead), rate, interval);
      return { distance, ahead };
    }

    // Follow two ends of a real walk, reaching a little way out
    // through the meadow. The result is a sequence of controls only.
    // The survey gets the footsteps even if we stumble or turn early.
    void garden_input (const ScriptStage& s,
                       const market::Neighbours& pair,
                       bool linger,
                       seconds_t t,
                       seconds_t interval,
                       InputFrame& input) {
      constexpr auto m = u::m;
      constexpr auto sec = u::s;
      const auto period = s.ground.period ();
      const auto feet = s.session.walker ().position ();
      const auto& ink = s.session.logic ().m_hospitality.footsteps;
      const market::company::Track line { pair.walk, pair.stations, {} };
      const auto gate = pair.walk.points.front ();
      const auto door = pair.walk.points.back ();
      const auto side = spatial::left_of (direction_of (door - gate));
      const auto bend = std::min (pair.walk.distance * .085f, 7.3f * m);
      const auto via = [&] (int i) {
        const auto d = pair.walk.distance * i / 32;
        // Taper to nothing within the two yards.
        const auto arc = std::max (0.f, 1.f - std::abs (16 - i) / 13.f);
        return line.at (d) + along (side, bend * arc * arc * (3.f - 2.f * arc));
      };
      const bool back = ink.reverse;
      const auto gap =
        length (terrain::torus_offset (plan (feet), via (16), period));
      const auto home =
        length (terrain::torus_offset (plan (feet), gate, period));
      if (environment ("MOPPE_MARKET_TRACE") &&
          std::fmod (seconds_value (t), 2.f) < seconds_value (interval))
        std::cerr << "moppe: between houses " << seconds_value (t) << " s, "
                  << meters_value (home) << " m from the gate, "
                  << meters_value (gap) << " m from the bend, "
                  << seconds_value (ink.longest) << " s pause, "
                  << (back ? "in" : "out") << ", " << int (ink.notice) << '\n';
      if (t < 1.14f * sec || (t > 12.f * sec && home < 1.63f * m))
        return;
      if (linger && gap < .81f * m && ink.longest < 3.63f * sec)
        return;
      SiteTrail walk;
      walk.distance = pair.walk.distance;
      walk.points.reserve (33);
      for (int i = 0; i <= 32; ++i)
        walk.points.push_back (via (back ? 32 - i : i));
      const auto q = along_trail (walk, plan (feet), period, 1.37f * m);
      const auto target =
        terrain::nearest_image (at_height (q, {}), feet, period);
      const auto read = steer_toward (s.session.walker (),
                                      target,
                                      2.67f * u::rad / sec,
                                      interval,
                                      input.look_yaw);
      if (read.ahead > .84f)
        input.drive = 1.f * control_signal[one];
    }

    // The operator has the same hands and buttons as any hiker. One
    // take gives the bundle to the first person coming up the path,
    // the other carries it all the way down to the shelter.
    void supper_input (const ScriptStage& s,
                       const market::Provisions& trip,
                       std::string_view script,
                       seconds_t t,
                       seconds_t interval,
                       InputFrame& input) {
      using Verb = Affordance::Verb;
      constexpr auto m = u::m;
      constexpr auto sec = u::s;
      const auto& logic = s.session.logic ();
      const auto& help = logic.m_hospitality;
      const auto* visit = help.last (trip.delivery);
      const auto feet = s.session.walker ().position ();
      const auto period = s.ground.period ();
      const auto clock = bus_time (logic);
      const auto& walk = trip.walk;
      const auto end = walk.points.back ();
      const auto gap =
        length (terrain::torus_offset (plan (feet), end, period));
      const auto who = market::keeper (
        trip,
        help,
        clock,
        period,
        [&] (plan_position_t p) {
          return mov::mesh_contact (s.ground.surface (), p).height;
        },
        feet);
      const auto apart = length (terrain::torus_offset (
        plan (feet), plan (who.walker.position), period));
      const auto use = [&] (Verb key, const char* name) {
        const auto all =
          affordances (s.session, s.ground.surface (), &s.around);
        const auto offer = all.for_button (Button::use);
        if (!offer || offer->verb != key)
          return false;
        input.use = true;
        if (environment ("MOPPE_MARKET_TRACE"))
          std::cerr << "moppe: at supper " << seconds_value (t) << " s, E "
                    << name << ", " << meters_value (gap) << " m to the shelter"
                    << ", " << meters_value (apart) << " m apart, clock "
                    << seconds_value (market::phase (clock)) << '\n';
        return true;
      };
      if (environment ("MOPPE_MARKET_TRACE") &&
          std::fmod (seconds_value (t), 3.f) < seconds_value (interval))
        std::cerr << "moppe: on foot " << seconds_value (t) << " s, "
                  << meters_value (gap) << " m to the shelter, "
                  << meters_value (apart) << " m apart, "
                  << meters_value (who.saved) << " m saved, home "
                  << seconds_value (who.home) << ", seated "
                  << logic.m_camp.resting << ", shared " << who.shared << '\n';
      if (logic.m_camp.resting) {
        if (logic.m_total_time - logic.m_camp.rest_time <= 5.3 * si::second)
          return;
        if (script == "market:early" && visit && !visit->started) {
          const auto offer =
            affordances (s.session, s.ground.surface (), &s.around)
              .for_button (Button::fire);
          if (offer && offer->verb == Verb::start_supper) {
            input.light_fire = true;
            if (environment ("MOPPE_MARKET_TRACE"))
              std::cerr << "moppe: at supper " << seconds_value (t)
                        << " s, T cook, clock "
                        << seconds_value (market::phase (clock)) << '\n';
            return;
          }
        }
        if (!use (Verb::wait_at_fire, "wait") && !who.shared)
          use (Verb::share_supper, "share");
        return;
      }
      if (t < 2.92f * sec) {
        if (t < 1.14f * sec && t + interval >= 1.14f * sec)
          use (Verb::take_portion, "take");
        return;
      }
      // Walk right up to a returned box, using the same reach and
      // button as a guest. Step back to see who comes to collect.
      if (script == "market:store" && trip.cupboard) {
        const auto& c = *trip.cupboard;
        const auto target = terrain::nearest_image (c.shelf.at, feet, period);
        const auto reach = length (plan (target) - plan (feet));
        const auto look = [&] (position_t p) {
          return steer_toward (s.session.walker (),
                               p,
                               2.64f * u::rad / sec,
                               interval,
                               input.look_yaw);
        };
        if (visit && visit->put_down) {
          if (seconds_between (clock, visit->given) < 1.16f * sec)
            return;
          const market::company::Track line { trip.walk,
                                              trip.stations,
                                              trip.table.forward };
          const auto clear = at_height (line.point (c.station - 3.74f * m), {});
          const auto wait = terrain::nearest_image (clear, feet, period);
          if (length (plan (wait) - plan (feet)) < .25f * m)
            look (target);
          else if (look (wait).ahead > .87f)
            input.drive = .74f * control_signal[one];
          return;
        }
        if (!visit && help.carrying && reach < 2.1f * m &&
            market::phase (clock) + 1.5f * sec < c.meet) {
          if (look (target).ahead > .976f) {
            if (reach < .616f * m && use (Verb::store_portion, "store"))
              return;
            input.drive = .58f * control_signal[one];
          }
          return;
        }
      }
      if (visit && seconds_between (clock, visit->given) <
                     (visit->meeting ? 6.18f : 1.4f) * sec)
        return;
      const bool by_fire = gap < 2.13f * m;
      const auto approach = trip.fire.ground ().local_offset (
        terrain::torus_offset (plan (trip.fire.at), end, period));
      const auto bench = trip.fire.ground ().world (
        (x_of (approach) < meters_t {} ? -1.33f : 1.33f) * m, 1.69f * m);
      const auto beside =
        length (terrain::torus_offset (plan (feet), bench, period));
      const bool down = by_fire && visit && beside < .42f * m;
      const auto goal = down               ? plan (trip.fire.at)
                        : by_fire && visit ? bench
                        : gap < .51f * m
                          ? plan (trip.fire.at)
                          : along_trail (walk, plan (feet), period, 1.27f * m);
      const auto target =
        terrain::nearest_image (at_height (goal, {}), feet, period);
      const auto read = steer_toward (s.session.walker (),
                                      target,
                                      2.58f * u::rad / sec,
                                      interval,
                                      input.look_yaw);
      if (down) {
        if (read.ahead > .94f)
          use (Verb::sit_bench, "sit");
        return;
      }
      if (gap < .51f * m && !visit) {
        if (read.ahead > .91f)
          use (Verb::leave_portion, "leave");
        return;
      }
      if (script != "market:parcel" && script != "market:early" &&
          help.carrying && apart < 1.69f * m &&
          use (Verb::give_portion, "give"))
        return;
      if (read.ahead < .84f)
        return;
      auto pace = 1.f;
      if (visit && visit->meeting && gap > 4.f * m)
        pace = std::clamp (
          .533f + .115f * (meters_value (apart) - 3.9f), .29f, .97f);
      input.drive = pace * control_signal[one];
    }

    // Set the camera down where a visitor could watch the work. The
    // cut to each pier depends on the distance still to go. Leave the
    // crossing itself to the ordinary ride cameras.
    void freight_camera (const ScriptStage& s,
                         const WalkScriptState& walk,
                         const Boatyard& yard,
                         const Jetty& client) {
      using Leg = WalkScriptState::Delivery::Leg;
      constexpr auto m = u::m;
      const auto& trip = walk.delivery;
      const auto leg = trip.leg;
      const auto elapsed = walk.time - trip.since;
      const auto period = s.ground.period ();
      const auto& session = s.session;
      const auto& pier = yard.jetty;
      const auto& bay = *yard.workshop;
      const auto feet = session.walker ().position ();
      const auto distance = [&] (const Jetty& j) {
        const auto tip = moved (j.root, j.out, j.length);
        return length (terrain::torus_offset (
          plan (session.boat ().position ()), plan (tip), period));
      };
      const auto tripod = [&] (const Jetty& j,
                               displacement_t from,
                               displacement_t to,
                               degrees_t field) {
        const auto pivot = terrain::nearest_image (j.root, feet, period);
        const auto transform = [&] (displacement_t p) {
          return along (left_of (j.out), x_of (p)) +
                 displacement ({}, y_of (p), {}) + along (j.out, z_of (p));
        };
        s.cameras.insert ({ .pivot = pivot,
                            .eye = transform (from),
                            .target = transform (to),
                            .lens = { field } });
      };
      const auto local = yard.waterline ().local (feet, period);
      const auto bench = bay.bench.top - y_of (pier.root) + yard.crossing.level;
      const auto sign = bay.side ();
      if (leg == Leg::table && walk.time < 3.64f * u::s) {
        tripod (pier,
                displacement (-1.68f * sign * m, bench + .67f * m, -2.54f * m),
                displacement (.45f * sign * m, bench + .11f * m, -6.73f * m),
                49.f * u::deg);
      } else if (leg <= Leg::lift ||
                 (leg == Leg::carry && elapsed < .73f * u::s)) {
        tripod (pier,
                displacement (.38f * sign * m, bench + .38f * m, -2.05f * m),
                displacement (
                  bay.bench.x - sign * .53f * m, bench + .24f * m, bay.bench_z),
                41.f * u::deg);
      } else if (leg == Leg::carry && z_of (local) < 3.8f * m) {
        tripod (pier,
                displacement (
                  -.86f * sign * m, bench + .33f * m, bay.back () + .34f * m),
                displacement (.15f * sign * m, .98f * m, 3.8f * m),
                49.f * u::deg);
      } else if (leg == Leg::carry && z_of (local) < pier.length - 3.15f * m) {
        tripod (pier,
                displacement (5.6f * m, 1.83f * m, pier.length - .43f * m),
                displacement ({}, .78f * m, pier.length - 3.94f * m),
                42.f * u::deg);
      } else if (leg <= Leg::load) {
        tripod (pier,
                displacement (3.f * m, 1.27f * m, pier.length - 3.17f * m),
                displacement (.92f * m, .56f * m, pier.length - 1.45f * m),
                36.f * u::deg);
      } else if (leg == Leg::launch ||
                 (leg == Leg::outward && elapsed < 4.65f * u::s) ||
                 (leg == Leg::homeward && elapsed > 10.f * u::s &&
                  distance (pier) < 20.f * m) ||
                 leg == Leg::finish) {
        tripod (pier,
                displacement (6.7f * m, 1.09f * m, pier.length + 5.3f * m),
                displacement (1.24f * m, .49f * m, pier.length + .71f * m),
                46.f * u::deg);
      } else if (leg == Leg::outward && distance (client) < 27.f * m) {
        tripod (client,
                displacement (1.57f * m, 1.12f * m, client.length - 4.93f * m),
                displacement (-1.51f * m, .13f * m, client.length + 2.9f * m),
                38.f * u::deg);
      } else if (leg == Leg::land || leg == Leg::unload) {
        tripod (client,
                displacement (-3.04f * m, 1.04f * m, client.length - 4.f * m),
                displacement (-.91f * m, .735f * m, client.length - 1.23f * m),
                43.5f * u::deg);
      } else if (leg == Leg::fit ||
                 (leg == Leg::inspect && elapsed < 1.87f * u::s)) {
        tripod (client,
                displacement (.86f * m, .96f * m, client.length + 1.96f * m),
                displacement (-.25f * m, .72f * m, client.length - .57f * m),
                46.f * u::deg);
      } else if (leg == Leg::inspect || leg == Leg::embark ||
                 (leg == Leg::homeward && elapsed < 8.f * u::s)) {
        tripod (client,
                displacement (-7.68f * m, 1.37f * m, client.length + 3.5f * m),
                displacement (-.76f * m, .51f * m, client.length - .63f * m),
                46.f * u::deg);
      }
    }

    // Every handoff waits for the real action. No change of place,
    // cargo, or repair state is made by the camera.
    InputFrame crossing_walk (const ScriptStage& s,
                              WalkScriptState& walk,
                              seconds_t interval,
                              bool round_trip) {
      using Leg = WalkScriptState::Delivery::Leg;
      using Place = ShoreRepair::Place;
      using Verb = Affordance::Verb;
      InputFrame input;
      const auto& yard = s.places.layout.boatyard;
      if (!yard || !yard->workshop || !s.around.pier)
        return input;
      if (const auto* camera = environment ("MOPPE_WALK_CAMERA");
          camera && std::string_view (camera) == "freight")
        freight_camera (s, walk, *yard, *s.around.pier);
      auto& trip = walk.delivery;
      const auto now = walk.time;
      const auto elapsed = now - trip.since;
      const auto& session = s.session;
      const auto& logic = session.logic ();
      const auto& board = logic.m_shore_repair;
      const auto& bay = *yard->workshop;
      const auto& boat = session.boat ();
      const auto& walker = session.walker ();
      const auto period = s.ground.period ();
      const auto site = yard->waterline ();
      const auto feet = walker.position ();
      const auto local = site.local (feet, period);
      const bool aboard = logic.m_doing == Doing::driving (Machine::boat);
      const auto go = [&] (Leg leg, const char* name) {
        trip.leg = leg;
        trip.since = now;
        std::cerr << "moppe: delivery " << seconds_value (now) << " s, " << name
                  << '\n';
      };
      const auto walk_to =
        [&] (position_t p, meters_t stop, control_signal_t pace) {
          const auto aim = terrain::nearest_image (p, feet, period);
          const auto read = steer_toward (
            walker, aim, 2.1f * u::rad / u::s, interval, input.look_yaw);
          if (read.distance > stop && read.ahead > .89f)
            input.drive = pace;
          return read.distance <= stop && read.ahead > .955f &&
                 walker.velocity ().magnitude () < .08f * u::m / u::s;
        };
      const auto use = [&] (Verb verb) {
        Affordances list;
        repair::offer (list, session, s.around);
        const auto offer = list.for_button (Button::use);
        input.use = offer && offer->verb == verb;
      };
      const auto face_boat = [&] {
        const bool loading = trip.leg == Leg::load || trip.leg == Leg::unload;
        const auto at = terrain::nearest_image (
          loading ? repair::cargo (boat) : boat.helm_seat (), feet, period);
        return steer_toward (
                 walker, at, 2.2f * u::rad / u::s, interval, input.look_yaw)
                 .ahead > .981f;
      };
      const auto tip = [&] (const Jetty& pier) {
        return moved (pier.root, pier.out, pier.length);
      };
      if (std::fmod (seconds_value (now), aboard ? 10.f : 3.f) <
          seconds_value (interval)) {
        const auto& pier =
          trip.leg >= Leg::embark ? yard->jetty : *s.around.pier;
        const auto distance = length (terrain::torus_offset (
          plan (boat.position ()), plan (tip (pier)), period));
        std::cerr << "moppe: skiff " << seconds_value (now) << " s, "
                  << meters_value (distance) << " m to pier, "
                  << speed_value (boat.velocity ().magnitude ()) << " m/s, "
                  << "leg " << int (trip.leg) << ", mark " << trip.next
                  << ", board " << int (board.place);
        if (!aboard) {
          const auto& dock = trip.leg >= Leg::land && trip.leg < Leg::finish
                               ? *s.around.pier
                               : yard->jetty;
          const auto p = SiteFrame { dock.root, dock.out }.local (feet, period);
          std::cerr << ", on foot " << meters_value (x_of (p)) << ' '
                    << meters_value (y_of (p)) << ' ' << meters_value (z_of (p))
                    << " rail "
                    << meters_value (length (terrain::torus_offset (
                         plan (feet), plan (repair::cargo (boat)), period)));
        }
        std::cerr << '\n';
      }
      switch (trip.leg) {
      case Leg::table: {
        if (elapsed < .85f * u::s)
          break;
        const auto stand = site.world (displacement (
          bay.bench.x - bay.side () * .873f * u::m, {}, bay.bench_z));
        if (walk_to (stand, .25f * u::m, .78f * control_signal[one]))
          go (Leg::lift, "at the bench");
        break;
      }
      case Leg::lift:
        if (board.place == Place::carried) {
          if (board.age >= WalkerPose::pick_time)
            go (Leg::carry, "carrying the board");
        } else if (walk_to (site.world (bay.pendant ()),
                            1.6f * u::m,
                            .45f * control_signal[one]) &&
                   elapsed > .87f * u::s)
          use (Verb::lift_plank);
        break;
      case Leg::carry:
        if (z_of (local) < .1f * u::m)
          walk_to (moved (yard->jetty.root, yard->jetty.out, .48f * u::m),
                   .14f * u::m,
                   .66f * control_signal[one]);
        else if (const auto step = repair::landing (boat, s.around);
                 step &&
                 walk_to (*step, .17f * u::m, .61f * control_signal[one]))
          go (Leg::load, "at the skiff");
        break;
      case Leg::load:
        if (board.place == Place::aboard) {
          if (board.age >= WalkerPose::pick_time)
            go (Leg::launch, "stowed");
        } else if (face_boat () && elapsed > .68f * u::s)
          use (Verb::load_plank);
        break;
      case Leg::launch:
      case Leg::embark:
        if (aboard) {
          trip.next = 1;
          if (trip.leg == Leg::launch)
            go (Leg::outward, "outward");
          else
            go (Leg::homeward, "homeward");
        } else if (face_boat () && elapsed > .55f * u::s &&
                   session.mount_within_reach () == Machine::boat)
          input.toggle_mount = true;
        break;
      case Leg::outward:
      case Leg::homeward: {
        if (elapsed < .9f * u::s)
          break;
        const auto order = steer_crossing (
          yard->crossing, boat, period, trip.leg == Leg::homeward, trip.next);
        input.drive = order.drive;
        input.turn = order.turn;
        if (order.arrived && repair::landing (boat, s.around)) {
          input.toggle_mount = true;
          if (trip.leg == Leg::outward)
            go (Leg::land, "alongside the broken deck");
          else
            go (Leg::finish, "home");
        }
        break;
      }
      case Leg::land:
        if (!aboard && elapsed > .75f * u::s)
          go (Leg::unload, "on the receiving pier");
        break;
      case Leg::unload:
        if (board.place == Place::carried) {
          if (board.age >= WalkerPose::pick_time)
            go (Leg::fit, "unloaded");
        } else if (face_boat ())
          use (Verb::unload_plank);
        break;
      case Leg::fit:
        if (board.place == Place::fastened) {
          if (board.age >= WalkerPose::pick_time)
            go (Leg::inspect, "fastened");
        } else if (walk_to (tip (*s.around.pier),
                            1.01f * u::m,
                            .39f * control_signal[one]) &&
                   elapsed > .72f * u::s)
          use (Verb::mend_pier);
        break;
      case Leg::inspect:
        if (round_trip && elapsed > 3.7f * u::s)
          go (Leg::embark, "leaving the new tread behind");
        break;
      case Leg::finish:
        break;
      }
      return input;
    }

  }

  void WalkScripts::stage (const ScriptStage& s) {
    stage_camp (s);
    stage_bank (s);
    stage_place (s);
    // Let the same take start fresh or after walking uphill in rain.
    // Exercise the real reservoirs without seeking the world, consuming
    // an item or changing the light, placement or clock of the shot.
    const auto* approach = environment ("MOPPE_WALK_APPROACH");
    if (!approach || std::string_view (approach) != "rain" ||
        !environment ("MOPPE_WALK") ||
        s.session.logic ().m_doing != Doing::on_foot ())
      return;
    auto& logic = s.session.logic ();
    constexpr auto dt = 1.f * u::s;
    const auto pace = velocity (speed_t {}, speed_t {}, 1.6f * u::m / u::s);
    BodyDrive drive { .effort = .58f * proportion[one],
                      .load = .32f * proportion[one],
                      .cold = .76f * proportion[one],
                      .moving = true };
    for (int i = 0; i < 8 * 60; ++i) {
      const auto weather =
        figure::exposure_at (i * dt,
                             .74f * scale_factor[one],
                             .12f * proportion[one],
                             1.f * proportion[one],
                             unit_direction (Vec3 (0, 0, -1)));
      logic.m_fabric.step (dt, weather, pace, false);
      drive.wetness =
        logic.m_fabric.saturation.numerical_value_in (one) * proportion[one];
      logic.m_body.step (dt, drive);
    }
  }

  void WalkScripts::stage_bank (const ScriptStage& s) {
    const char* walk = moppe::environment ("MOPPE_WALK");
    const bool swim = walk && std::string_view (walk) == "swim";
    if (!walk || (!swim && std::string_view (walk) != "fish") ||
        s.session.logic ().m_doing != Doing::on_foot ())
      return;
    const auto sheets = s.ground.generated.water_view ();
    const auto depth_at = [&] (const position_t& at) {
      const terrain::SurfaceElevation water = terrain::surface_elevation_point (
        still_water_at (s.ground.world, s.ground.surface (), sheets, at));
      const terrain::SurfaceElevation ground = s.ground.elevation (plan (at));
      return meters_t (water - ground);
    };
    constexpr meters_t step = 4.0f * u::m;
    const position_t near = swim ? s.session.boat ().position () : s.spawn;
    for (int ring = 0; ring < 160; ++ring) {
      const meters_t radius = step * ring;
      const int count =
        std::max (1,
                  static_cast<int> (
                    (2.0f * PI * radius / step).numerical_value_in (one)));
      for (int k = 0; k < count; ++k) {
        const radians_t a = 2.0f * PI * k / count * u::rad;
        position_t stand = position (position_value (near) +
                                     Vec3 (std::cos (radians_value (a)),
                                           0.0f,
                                           std::sin (radians_value (a))) *
                                       meters_value (radius));
        const meters_t depth = depth_at (stand);
        if (swim ? depth < 2.2f * u::m : depth > -0.3f * u::m)
          continue;
        for (int d = 0; d < 16; ++d) {
          const radians_t b = 2.0f * PI * d / 16 * u::rad;
          const direction_t out = unit_direction (Vec3 (
            std::cos (radians_value (b)), 0.0f, std::sin (radians_value (b))));
          // A short cast from dry ground, or room to dive and swim a
          // few lengths starting beside the moorings.
          const auto depth_out = [&] (meters_t distance) {
            return depth_at (stand + quantity_cast<isq::position_vector> (
                                       along (out, distance)));
          };
          if (swim ? depth_out (15.0f * u::m) < 4.8f * u::m ||
                       depth_out (36.0f * u::m) < 4.8f * u::m
                   : depth_out (4.5f * u::m) < 0.5f * u::m ||
                       depth_out (8.0f * u::m) < 0.8f * u::m)
            continue;
          stand = terrain::at_elevation (
            plan (stand), s.ground.elevation (plan (stand)) + 0.1f * u::m);
          if (swim) {
            stand = at_height (
              plan (stand),
              water_surface_at (
                s.ground.world, s.ground.surface (), sheets, stand, {}) -
                1.45f * u::m);
          }
          s.session.walker ().spawn (stand, out);
          s.session.logic ().m_fp_eye = s.session.walker ().eye_position ();
          std::cerr << "moppe: " << walk << " script: a bank "
                    << length (position_value (stand) -
                               position_value (s.spawn))
                    << " m from the spawn" << std::endl;
          return;
        }
      }
    }
    std::cerr << "moppe: " << walk << " script: no open water near the spawn\n";
  }

  void WalkScripts::stage_place (const ScriptStage& s) {
    const char* walk = moppe::environment ("MOPPE_WALK");
    if (!walk || s.session.logic ().m_doing != Doing::on_foot ())
      return;
    const std::string_view script (walk);
    if (riga::reel::selected (script)) {
      riga::reel::stage (s, script);
      return;
    }
    // Where the walker stands, and what they face.
    std::optional<std::pair<position_t, position_t>> stand;
    const bool road = script == "feel" || script == "gait:road" ||
                      script == "turn:road" || script == "recovery:road" ||
                      script == "knivsta";
    const bool gait = script == "gait" || script == "gait:pair" || road;
    if (road) {
      // The grass can hide both feet in the middle of a stride.
      if (const auto lane = staging_lane (s.ground.generated.roads (),
                                          s.ground.generated.road_surface (),
                                          s.ground.period (),
                                          plan (s.spawn)))
        stand = { s.ground.on_ground (lane->start),
                  s.ground.on_ground (lane->end) };
      else
        std::cerr << "moppe: no straight road for gait, using open ground\n";
    }
    if (gait) {
      // Keep the side camera clear too. At the usual starting spot the
      // run takes the hiker past a garage and into the pond.
      for (int ring = 1; ring <= 8 && !stand; ++ring)
        for (int i = 0; i < 32 && !stand; ++i) {
          const radians_t a = (PI2 * i / 32.0f) * u::rad;
          const direction_t out =
            unit_direction (Vec3 (libm::sin (a), 0, libm::cos (a)));
          const direction_t way = left_of (out);
          const position_t start =
            moved (s.spawn, along (out, (22 + 15 * ring) * u::m));
          bool clear = true;
          for (int j = 0; j <= 30; j += 3)
            if (!s.ground.open (plan (moved (start, along (way, j * u::m))),
                                4.8f * u::m,
                                1.65f * u::m)) {
              clear = false;
              break;
            }
          if (clear) {
            // A second client can follow a parallel track to check the
            // companion's clothes and gait without sharing its footprints.
            const auto lane = script == "gait:pair"
                                ? moved (start, along (out, 1.35f * u::m))
                                : start;
            stand = { lane, moved (lane, along (way, 30.0f * u::m)) };
          }
        }
    } else if (script == "orchard" && s.places.orchard.grove) {
      const auto start = s.ground.on_ground (OrchardCoast::lane ({}));
      stand = { start, s.ground.on_ground (OrchardCoast::ahead (start)) };
    } else if (script == "passenger") {
      // Start just behind the far latch. The regular mount key and
      // boarding camera choose sides from the actual standing point.
      const auto car = s.session.machine_body (Machine::caddy);
      const auto door = displacement (caddy_model::door_right);
      stand = { car.point (door + displacement (
                                    -.16f * u::m, meters_t {}, -.40f * u::m)),
                car.point (displacement (caddy_model::seat_passenger)) };
    } else if (whole_round (script)) {
      const auto& day = s.places.layout.market;
      const auto trip = day ? outing (*day) : std::nullopt;
      if (!trip) {
        std::cerr << "moppe: no round trip from this market\n";
        return;
      }
      const auto& path = trip->carrier.walk.points;
      if (trip->carrier.deck_length > meters_t {}) {
        const auto back = direction_of (path.front () - path[1]);
        stand = { at_height (path.front () + along (back, .602f * u::m),
                             trip->carrier.deck_height + .066f * u::m),
                  at_height (path[1], trip->carrier.deck_height) };
      } else {
        // A guest starts beside the grower, clear of the parcel.
        const auto side = spatial::left_of (direction_of (path[1] - path[0]));
        const auto beside = path.front () - along (side, .826f * u::m);
        stand = { s.ground.on_ground (beside), s.ground.on_ground (path[1]) };
      }
      std::cerr << "moppe: visiting "
                << day->name (
                     day->traffic.deliveries[trip->meal.delivery].destination)
                << " from " << day->halls[trip->job.load.hall].name << '\n';
    } else if (at_garden (script)) {
      const auto& day = s.places.layout.market;
      const auto* pair = day ? in_garden (*day) : nullptr;
      if (!pair || (script == "market:lookout" && !pair->bench)) {
        std::cerr << "moppe: no garden walk here\n";
        return;
      }
      const auto base = script == "market:flowers" ? trading_place (s, *pair)
                        : script == "market:door"  ? pair->door
                                                   : pair->gate;
      if (taking_lane (script)) {
        const auto& points = pair->walk.points;
        // Stand alongside the gardener, clear of the basket hook.
        const auto side =
          spatial::left_of (direction_of (points[1] - points[0]));
        const auto start = points[0] - along (side, .744f * u::m);
        stand = { s.ground.on_ground (start), s.ground.on_ground (points[1]) };
      } else if (script == "market:lookout") {
        const auto& seat = *pair->bench;
        const auto step = seat.ground ().world (.21f * u::m, .95f * u::m);
        stand = { s.ground.on_ground (step), trading_place (s, *pair).at };
      } else {
        const auto on_road = base.ground ().world (-4.3f * u::m, 4.27f * u::m);
        stand = { s.ground.on_ground (on_road),
                  s.ground.on_ground (plan (base.at)) };
      }
      if (const auto* start = environment ("MOPPE_MARKET_START")) {
        const auto dt = std::strtod (start, nullptr);
        if (std::isfinite (dt) && dt > 0.)
          s.session.logic ().m_bus_lead = dt * si::second;
      } else if (script == "market:flowers") {
        s.session.logic ().m_bus_lead = duration_t (pair->join - 7.f * u::s);
      }
      std::cerr << "moppe: on the way to " << day->name (pair->garden) << '\n';
    } else if (script == "market" || script == "market:lift" ||
               script == "market:back" || from_counter (script) ||
               script == "market:fire" || script == "market:road" ||
               script == "market:guest" || script == "market:wait" ||
               script == "market:greens" || script == "market:fish") {
      const auto& day = s.places.layout.market;
      const auto* chosen = day ? visit_market (*day, script) : nullptr;
      if (!chosen) {
        std::cerr << "moppe: no room at that market\n";
        return;
      }
      if (const auto* start = environment ("MOPPE_MARKET_START")) {
        const auto dt = std::strtod (start, nullptr);
        if (std::isfinite (dt) && dt > 0.)
          s.session.logic ().m_bus_lead = dt * si::second;
      }
      const auto& f = chosen->frame;
      if (script == "market:greens" || script == "market:fish") {
        for (const auto& e : day->errands)
          if (&day->halls[e.hall] == chosen &&
              (e.goods == market::Goods::herring) ==
                (script == "market:fish")) {
            const auto& points = e.walk.points;
            const auto face = spatial::level_dir (at_height (points[1], {}) -
                                                  at_height (points[0], {}));
            const auto start = s.ground.on_ground (points.front ());
            const auto origin =
              e.deck_length > meters_t {}
                ? moved (start, face, e.deck_length + 3.f * u::m)
                : moved (moved (start, face, 7.f * u::m),
                         left_of (face),
                         3.f * u::m);
            stand = { origin, start };
            break;
          }
      } else if (from_counter (script) || script == "market:fire") {
        const auto& trip = *supper_walk (*day);
        const bool at_fire = script == "market:fire";
        const auto& path = trip.walk.points;
        const auto from =
          at_fire ? trip.fire.ground ().world (2.43f * u::m, 3.66f * u::m)
                  : path.front ();
        stand = { s.ground.on_ground (from),
                  at_fire ? trip.fire.at : trip.table.at };
        if (!environment ("MOPPE_MARKET_START"))
          s.session.logic ().m_bus_lead = duration_t (
            at_fire ? trip.home - 9.f * u::s : trip.ready + 1.8f * u::s);
      } else if (script == "market:lift" || script == "market:back") {
        const bool returning = script == "market:back";
        for (const auto& job : day->hauls)
          if (&day->halls[returning ? job.unload.hall : job.load.hall] ==
              chosen) {
            const auto truck =
              (returning ? job.unload : job.load).parking.frame;
            if (returning && !environment ("MOPPE_MARKET_START"))
              s.session.logic ().m_bus_lead =
                duration_t (job.unload.back + 15.f * u::s);
            stand = { s.ground.on_ground (
                        truck.world (-2.51f * u::m, -.32f * u::m)),
                      s.ground.on_ground (truck.world ({}, .37f * u::m)) };
            break;
          }
      } else if (script == "market:road") {
        for (const auto& job : day->hauls) {
          if (&day->halls[job.load.hall] != chosen &&
              &day->halls[job.unload.hall] != chosen)
            continue;
          const auto& run = day->traffic.runs[job.run];
          const auto now = market::phase (bus_time (s.session.logic ()));
          const auto frame = job.at (run, now + 3.68f * u::s).frame;
          stand = { s.ground.on_ground (frame.world (-6.3f * u::m, {})),
                    s.ground.on_ground (frame.at) };
        }
      } else if (script == "market:guest" || script == "market:wait") {
        const auto seat = f.world (*chosen->bay.guest);
        stand = { moved (seat, f.across (), chosen->bay.side () * .86f * u::m),
                  chosen->table () };
      } else {
        stand = { moved (f.at, f.forward, 4.2f * u::m),
                  f.world (displacement (
                    {}, chosen->bay.tie - .7f * u::m, chosen->bay.bench_z)) };
      }
      std::cerr << "moppe: at market in " << chosen->name << '\n';
    } else if (script == "harbor" || script == "harbor:road") {
      const auto* port = visit_harbor (s.places.layout);
      if (!port) {
        std::cerr << "moppe: no working harbor by that name\n";
        return;
      }
      const auto& pier = port->jetty;
      const auto& walk = port->walk.points;
      if (script == "harbor:road")
        stand = { s.ground.on_ground (walk.front ()),
                  s.ground.on_ground (walk[1]) };
      else
        stand = { moved (pier.root, pier.out, -10.6f * u::m),
                  moved (pier.root, pier.out, pier.length) };
      std::cerr << "moppe: carrying lane to " << port->name << '\n';
    } else if (script == "shore:yard" || script == "shore:home" ||
               script == "shore:delivery" || script == "shore:return") {
      const auto& yard = s.places.layout.boatyard;
      if (!yard) {
        std::cerr << "moppe: no boatyard for this visit\n";
        return;
      }
      const auto& jetty = yard->jetty;
      const auto& path = yard->path.points;
      if (script == "shore:home")
        stand = { s.ground.on_ground (path.front ()),
                  s.ground.on_ground (path[1]) };
      else
        stand = { moved (jetty.root, jetty.out, -12.f * u::m),
                  moved (jetty.root, jetty.out, jetty.length) };
    } else if (script == "shore:guest") {
      const auto& yard = s.places.layout.boatyard;
      if (!yard || !yard->workshop || !yard->workshop->guest) {
        std::cerr << "moppe: no seat under this roof\n";
        return;
      }
      const auto& bay = *yard->workshop;
      const auto site = yard->waterline ();
      const auto seat = site.world (*bay.guest);
      stand = { moved (seat, site.across (), bay.side () * .86f * u::m),
                site.world (bay.pendant ()) };
    } else if (script == "shore:tree") {
      const auto& bench = s.places.layout.tree_bench;
      if (!bench) {
        std::cerr << "moppe: no seat at the glade for shore:tree\n";
        return;
      }
      const auto seat = bench->seat (bench->outlook);
      stand = { moved (seat, bench->at (bench->outlook), 1.24f * u::m), seat };
    } else if (script == "shore:visit") {
      if (!s.around.pier || !s.around.pier->fitted)
        return;
      const auto& pier = *s.around.pier;
      stand = { moved (pier.root, pier.out, pier.length - 5.2f * u::m),
                moved (pier.root, pier.out, pier.length) };
    } else if (script == "shore:mend") {
      if (!s.places.shore || !s.places.shore->jetty ||
          !s.session.logic ().m_shore_repair.deliver (*s.places.shore->jetty)) {
        std::cerr << "moppe: shore:mend needs a pier missing its last board\n";
        return;
      }
      const auto& pier = *s.places.shore->jetty;
      stand = { moved (pier.root, pier.out, -.14f * u::m),
                moved (pier.root, pier.out, pier.length) };
    } else if (script == "shore:launch") {
      if (!s.places.shore || !s.places.shore->jetty) {
        std::cerr << "moppe: no landing pier for shore:launch\n";
        return;
      }
      const auto& pier = *s.places.shore->jetty;
      const auto berth = shore_skiff_berth (pier, s.ground.place_ground ());
      if (!berth || s.ground.frozen_water (plan (*berth))) {
        std::cerr << "moppe: no open water for shore:launch\n";
        return;
      }
      s.session.boat ().place (*berth, pier.out, y_of (*berth));
      stand = { pier.root, moved (pier.root, pier.out, pier.length) };
    } else if (script == "shore:trail" && s.places.shore) {
      const auto& path = s.places.shore->trail.points;
      stand = { s.ground.on_ground (path.front ()),
                s.ground.on_ground (path[1]) };
    } else if (script == "shore:seat" && s.places.shore) {
      const auto& seat = s.places.convivial.props[s.places.shore->seat];
      stand = { moved (seat.at, seat.forward, .85f * u::m),
                moved (seat.at, seat.forward, 10.f * u::m) };
    } else if (script == "shore" && s.places.shore) {
      // Start on the last approach, facing the seat across the bend.
      const auto& path = s.places.shore->trail.points;
      const auto seat = s.places.convivial.props[s.places.shore->seat].at;
      const auto period = s.ground.period ();
      const auto distance = [&] (plan_position_t p) {
        return length (terrain::torus_offset (plan (seat), p, period));
      };
      auto i =
        std::min_element (path.begin (), path.end (), [&] (auto a, auto b) {
          return distance (a) < distance (b);
        });
      auto p = *i;
      auto back = 17.f * u::m;
      while (i != path.begin () && back > meters_t {}) {
        const auto step = *--i - p;
        const auto span = length (step);
        if (span > back)
          p += step * scalar_value (back / span);
        else
          p = *i;
        back -= span;
      }
      const auto at = s.ground.on_ground (p);
      stand = { at, terrain::nearest_image (seat, at, period) };
    } else if (script == "bunker" || script == "bench" || script == "shelter" ||
               script == "steam") {
      // Start turned across the opening, close enough to use the seat.
      // The tripod looks over the fire toward the sleeping platform.
      const bool bench = script == "bench";
      const auto kind =
        bench ? ConvivialPropKind::ViewBench : ConvivialPropKind::Campsite;
      for (const auto& prop : s.places.convivial.props)
        if (prop.kind == kind) {
          if (script == "bunker") {
            stand = { moved (prop.at,
                             along (prop.forward, 4.f * u::m) +
                               along (left_of (prop.forward), 1.6f * u::m)),
                      prop.at };
            break;
          }
          if (script == "steam") {
            s.session.logic ().m_canteen.state = Canteen::State::raw;
            stand = { moved (prop.at, along (prop.forward, 1.17f * u::m)),
                      prop.at };
            break;
          }
          const auto across = left_of (prop.forward);
          const auto at =
            moved (prop.at,
                   along (prop.forward, (bench ? .64f : -1.12f) * u::m) +
                     along (across, .38f * u::m));
          stand = { at, moved (at, along (across, -1.f * u::m)) };
          break;
        }
    } else if (script == "landing" && s.places.layout.landing) {
      // On the strand, looking past the jetty to the skiff beside it.
      const Landing& landing = *s.places.layout.landing;
      const position_t berth_at = landing.berth.point_for (
        terrain::world_origin, landing.jetty.root, s.places.layout.period);
      const displacement_t back =
        quantity_cast<isq::displacement> (landing.jetty.root - berth_at);
      const position_t tip = moved (
        landing.jetty.root, along (landing.jetty.out, landing.jetty.length));
      const displacement_t aside =
        quantity_cast<isq::displacement> (berth_at - tip);
      stand = { moved (berth_at, back * 0.55f + aside * 6.0f), berth_at };
    } else if (script == "sanctuary" && !s.places.layout.sanctuaries.empty ()) {
      const Sanctuary& sanctuary = s.places.layout.sanctuaries.front ();
      // Inside the wall by its gap, on the level top, facing the fire.
      stand = { moved (
                  sanctuary.centre,
                  along (sanctuary.gate, sanctuary.wall_radius - 1.8f * u::m)),
                sanctuary.centre };
    } else if (script == "house" || script == "indoors" || script == "bed") {
      // Before the farmhouse's open door, or inside by the back wall
      // looking out through it.
      for (const Farm& farm : s.places.layout.farms)
        for (const Building& b : farm.buildings)
          if (!stand && !farm.ruined && b.kind == Building::Kind::house) {
            const direction_t left = left_of (b.forward);
            const position_t door = moved (
              b.at, along (b.forward, 2.5f * u::m) - along (left, 0.9f * u::m));
            if (script == "bed") {
              stand = std::pair (moved (b.at,
                                        along (left, -1.74f * u::m) -
                                          along (b.forward, .38f * u::m)),
                                 moved (b.at,
                                        along (left, -2.25f * u::m) -
                                          along (b.forward, 1.5f * u::m)));
              continue;
            }
            stand =
              script == "house"
                ? std::pair (moved (door, along (b.forward, 6.0f * u::m)), door)
                : std::pair (moved (b.at,
                                    along (b.forward, -1.6f * u::m) +
                                      along (left, 0.6f * u::m)),
                             door);
          }
    } else if (script == "wagtail") {
      const auto& flocks = s.session.logic ().m_flocks;
      for (std::size_t i = 0; i < flocks.size (); ++i) {
        if (flocks[i].kind != sky::Kind::wagtail ||
            flocks[i].site != sky::Site::fence)
          continue;
        const auto at = flocks[i].centre;
        const auto front = s.places.base.house.building.forward;
        stand = { moved (at, along (front, 9.f * u::m)), at };
        s.cameras.watch_flock (i, front);
        break;
      }
    } else if (script == "oystercatchers") {
      const auto& flocks = s.session.logic ().m_flocks;
      for (std::size_t i = 0; i < flocks.size (); ++i) {
        const auto& f = flocks[i];
        if (f.kind != sky::Kind::oystercatcher || f.site != sky::Site::coast ||
            f.count != 2 || f.seed % 127 < 20 || f.seed % 127 > 118)
          continue;
        const auto inland =
          unit_direction ({ -libm::cos (f.escape), 0, libm::sin (f.escape) });
        stand = { moved (f.centre, along (inland, 37.f * u::m)), f.centre };
        s.cameras.watch_flock (i, inland);
        break;
      }
    } else if (script == "swallows") {
      const auto& flocks = s.session.logic ().m_flocks;
      for (std::size_t i = 0; i < flocks.size (); ++i) {
        const auto& f = flocks[i];
        if (f.kind != sky::Kind::swallow || f.site != sky::Site::wire)
          continue;
        // Join a resting flock just as its wire song starts.
        auto lead = (217 - f.seed % 127) % 127;
        lead += (7 - (lead + f.seed % 7) % 7) % 7;
        s.session.logic ().m_bus_lead = double (lead) * si::second;
        const auto front = unit_direction (
          Vec3 (libm::sin (f.outward), 0, libm::cos (f.outward)));
        stand = { moved (f.centre, along (front, 7.f * u::m)), f.centre };
        s.cameras.watch_flock (i, front);
        break;
      }
    } else if (script == "mallards") {
      const auto& flocks = s.session.logic ().m_flocks;
      // Prefer a wild bank. Passing traffic near the landing can flush
      // the pair before the skiff even gets under way.
      for (std::size_t i = flocks.size (); i-- > 0;) {
        const auto& f = flocks[i];
        if (f.kind != sky::Kind::mallard || f.site != sky::Site::afloat ||
            f.count != 2 ||
            s.ground.on_road (plan (f.centre), 40.f * u::m, true))
          continue;
        for (int j = 0; j < 12; ++j) {
          const auto a = (j + 3) * PI / 6 * u::rad;
          const auto way =
            unit_direction (Vec3 (libm::sin (a), 0, libm::cos (a)));
          const auto back = [&] (int k) {
            return plan (f.centre) - plan (along (way, k * u::m));
          };
          int k = 1;
          while (k <= 36 && s.ground.water_depth (back (k)) > .85f * u::m)
            ++k;
          if (k <= 36)
            continue;
          const auto start =
            terrain::at_elevation (back (32), s.ground.still_water (back (32)));
          s.session.boat ().place (start, way, y_of (start));
          s.session.set_mode (Doing::driving (Machine::boat));
          s.cameras.watch_flock (i, way);
          return;
        }
      }
    } else if (script == "eagle") {
      const auto& flocks = s.session.logic ().m_flocks;
      for (std::size_t i = 0; i < flocks.size (); ++i)
        if (flocks[i].kind == sky::Kind::eagle) {
          s.cameras.watch_flock (i, unit_direction (Vec3 (1, 0, 0)));
          break;
        }
    } else if (script == "great-tit") {
      const auto& flocks = s.session.logic ().m_flocks;
      for (std::size_t i = 0; i < flocks.size (); ++i) {
        const auto& pair = flocks[i];
        if (pair.kind != sky::Kind::tit)
          continue;
        const auto front = unit_direction (Vec3 (0, 0, 1));
        stand = { moved (pair.centre, along (front, 7.f * u::m)), pair.centre };
        s.cameras.watch_flock (i, front);
        if (pair.seed % 7 == 0 && pair.seed % 127 < 110)
          break;
      }
    } else if (script == "sandpiper") {
      const auto& flocks = s.session.logic ().m_flocks;
      for (std::size_t i = 0; i < flocks.size (); ++i) {
        const auto& f = flocks[i];
        if (f.kind != sky::Kind::sandpiper)
          continue;
        const auto out =
          unit_direction ({ libm::sin (f.escape), 0, libm::cos (f.escape) });
        const auto at = f.seats.front ();
        const auto start = moved (at, along (out, -18.f * u::m));
        if (s.ground.water_depth (plan (start)) > terrain::ElevationChange {})
          continue;
        stand = { start, at };
        s.cameras.watch_flock (i, out);
        break;
      }
    } else if (script == "birds" || script == "cranes" ||
               script == "murmuration") {
      const auto& flocks = s.session.logic ().m_flocks;
      const auto site = script == "birds"    ? sky::Site::fence
                        : script == "cranes" ? sky::Site::passage
                                             : sky::Site::roost;
      for (std::size_t i = 0; i < flocks.size (); ++i) {
        if (flocks[i].site != site)
          continue;
        const auto at = flocks[i].centre;
        const auto front = s.places.base.house.building.forward;
        if (site == sky::Site::fence)
          stand = { moved (at, along (front, 16.f * u::m)), at };
        s.cameras.watch_flock (i, front);
        break;
      }
    } else if (script.starts_with ("animals") &&
               !s.session.animals ().animals ().empty ()) {
      // MOPPE_WALK=animals[:SPECIES]: a little outside the wariness of
      // the nearest herd of that kind (or of stock, or of anything),
      // looking at it.
      const std::string_view kind =
        script.size () > 8 ? script.substr (8) : std::string_view ();
      const auto wanted = [kind] (const Animal& a, bool stock) {
        if (kind.empty ())
          return traits (a.species).stock == stock;
        std::string name = traits (a.species).name;
        std::ranges::replace (name, ' ', '_');
        return name == kind;
      };
      const Animal* best = nullptr;
      meters_t best_d = 1e9f * u::m;
      for (const bool stock : { true, false }) {
        for (const Animal& a : s.session.animals ().animals ()) {
          const plan_displacement_t apart = plan (a.position) - plan (s.spawn);
          const meters_t d = libm::hypot (x_of (apart), z_of (apart));
          if (wanted (a, stock) && d < best_d) {
            best_d = d;
            best = &a;
          }
        }
        if (best)
          break;
      }
      if (best) {
        displacement_t sum {};
        int n = 0;
        for (const Animal& a : s.session.animals ().animals ())
          if (a.herd == best->herd) {
            sum += quantity_cast<isq::displacement> (a.position -
                                                     position (Vec3 ()));
            ++n;
          }
        const position_t middle =
          moved (position (Vec3 ()), sum * (1.0f / static_cast<float> (n)));
        // Of a few ways in, the first on dry ground.
        const AnimalGround g = s.places.animal_ground (s.ground);
        const SpeciesTraits& t = traits (best->species);
        const meters_t away = t.stock ? 9.0f * u::m : 2.0f * t.wary;
        for (int k = 0; k < 12 && !stand; ++k) {
          const radians_t angle = 0.5236f * k * u::rad;
          const direction_t ray =
            unit_direction (Vec3 (libm::cos (angle), 0.0f, libm::sin (angle)));
          const position_t at = moved (middle, along (ray, away));
          if (g.dry (plan (at)))
            stand = { at, middle };
        }
        std::optional<direction_t> side;
        if (stand) {
          const direction_t in = flat_direction (
            stand->first, middle, unit_direction (Vec3 (0, 0, 1)));
          side = left_of (in);
        }
        s.cameras.watch (static_cast<std::size_t> (
                           best - s.session.animals ().animals ().data ()),
                         side);
      }
    } else if (script == "barn" || script == "byre" || script == "eggs" ||
               script == "hens") {
      // MOPPE_WALK=barn: before the doors of the barn lived in nearest
      // the spawn, looking in; byre: inside it, looking at the stalls;
      // eggs: by its nest boxes, facing them; hens: looking at the
      // hens' corner, its perches and nest boxes.
      const Building* nearest = nullptr;
      meters_t best = 1e9f * u::m;
      for (const Farm& farm : s.places.layout.farms)
        for (const Building& b : farm.buildings)
          if (farm.kept && !farm.ruined && b.kind == Building::Kind::barn) {
            const plan_displacement_t apart = plan (b.at) - plan (s.spawn);
            const meters_t d = libm::hypot (x_of (apart), z_of (apart));
            if (d < best) {
              best = d;
              nearest = &b;
            }
          }
      if (nearest) {
        const Mat4 frame = building_frame (*nearest);
        m_state.barn = frame;
        // A place in the barn's own frame.
        const auto at = [&] (meters_t x, meters_t z) {
          return position (frame.transform_point (
            Vec3 (meters_value (x), 0.0f, meters_value (z))));
        };
        if (script == "barn")
          stand = { at (0.8f * u::m, barn_front + 7.0f * u::m),
                    at (0.0f * u::m, 0.0f * u::m) };
        else if (script == "byre")
          stand = { at (-2.0f * u::m, 2.6f * u::m),
                    at (3.0f * u::m, -3.2f * u::m) };
        else if (script == "hens")
          stand = { at (-1.6f * u::m, 0.6f * u::m),
                    at (-5.0f * u::m, -3.3f * u::m) };
        else
          stand = { at (-4.3f * u::m, -2.6f * u::m),
                    at (-6.0f * u::m, -2.6f * u::m) };
      }
    } else if (script.starts_with ("bus-stop") &&
               !s.places.bus.stops ().empty ()) {
      // MOPPE_WALK=bus-stop[:N]: on the verge a little back from the
      // Nth stop (the first, where the first bus stands as play begins),
      // looking past its sign up the road the bus goes on along.
      std::size_t n = 0;
      if (script.size () > 9)
        n = static_cast<std::size_t> (std::strtoul (
              std::string (script.substr (9)).c_str (), nullptr, 10)) %
            s.places.bus.stops ().size ();
      const BusStop& stop = s.places.bus.stops ()[n];
      const position_t sign = stop.sign.point_for (
        terrain::world_origin, s.spawn, s.places.layout.period);
      const direction_t& forward = stop.forward;
      const direction_t right = -left_of (forward);
      stand = {
        moved (sign,
               along (forward, -15.0f * u::m) + along (right, 7.0f * u::m)),
        moved (sign, along (forward, 2.0f * u::m) - along (right, 6.0f * u::m))
      };
    } else if (script == "bus-ride" && !s.places.bus.empty ()) {
      // MOPPE_WALK=bus-ride: by the door of the first bus, standing at
      // the first stop as play begins, facing it; the script boards.
      const auto poses = s.places.bus.where (play_time (0.0));
      if (!poses.empty ()) {
        const BusPose& bus = poses.front ();
        const position_t door = bus_door (bus);
        const direction_t& forward = bus.forward;
        stand = { moved (door, along (forward, -1.5f * u::m)),
                  moved (door, along (forward, 2.0f * u::m)) };
      }
    } else if (script == "school" && school_at (s.places.layout)) {
      const auto& b = *school_at (s.places.layout);
      stand = { moved (b.at, along (b.forward, 9.f * u::m)), b.at };
    } else if ((script == "waterpark" || script == "flume") &&
               s.places.riga.hola) {
      const auto& plot = s.places.riga.hola->plot;
      const auto z = script == "flume" ? -5.84f : -2.52f;
      stand = { plot.world (displacement (-7.5f * u::m, {}, z * u::m)),
                plot.world (displacement (-7.5f * u::m, {}, -8.5f * u::m)) };
    } else if (script == "hola" && s.places.riga.hola) {
      const auto& site = *s.places.riga.hola;
      if (const auto* camera = environment ("MOPPE_WALK_CAMERA");
          camera && std::string_view (camera) == "arrival") {
        const auto bay =
          site.plot.world (displacement (2.2f * u::m, {}, 23.f * u::m));
        s.session.caddy ().place (
          s.ground.on_ground (plan (bay)),
          flat_direction (bay, site.plot.at, site.facing));
      }
      stand = { site.arrival, site.plot.at };
    } else if (script == "treehouse" && s.places.riga.fukusima) {
      const auto door = treehouse_frame (*s.places.riga.fukusima);
      stand = { door.world (displacement (Vec3 (7.94f, 0, .117f))),
                door.world (displacement (Vec3 (1.39f, 2.329f, .117f))) };
    } else if (script == "gangway" && s.places.riga.fukusima &&
               s.places.riga.fukusima->waterfront) {
      const auto& shore = *s.places.riga.fukusima;
      stand = { moved (shore.steps.at,
                       along (shore.steps.forward, -1.6f * u::m)),
                shore.pier.at };
    } else if (script == "farm" && !s.places.layout.farms.empty () &&
               !s.places.layout.farms.front ().buildings.empty ()) {
      const Building& b = s.places.layout.farms.front ().buildings.front ();
      stand = { moved (b.at,
                       along (b.forward, 16.0f * u::m) +
                         along (left_of (b.forward), 9.0f * u::m)),
                b.at };
    }
    if (!stand)
      return;
    // Spawn on the same support the walker will probe on the first
    // tick. Starting on the bare height field under a raised road makes
    // the body play a step up while the camera is already at full height.
    // A return visit starts out on the dry deck. Sampling the
    // terrain there would put both feet on the bottom of the lake.
    const auto at = script == "shore:visit" || whole_round (script)
                      ? stand->first
                      : s.ground.on_ground (plan (stand->first));
    const direction_t facing =
      flat_direction (at, stand->second, unit_direction (Vec3 (0, 0, 1)));
    s.session.walker ().spawn (at, facing);
    s.session.logic ().m_fp_eye = s.session.walker ().eye_position ();
    s.session.settle_camera (s.ground.surface ());
    std::cerr << "moppe: walk: " << script << " at " << position_value (at)[0]
              << ' ' << position_value (at)[2] << std::endl;
  }

  void WalkScripts::stage_camp (const ScriptStage& s) {
    const char* walk = moppe::environment ("MOPPE_WALK");
    if (!walk ||
        (std::string_view (walk) != "camp" &&
         std::string_view (walk) != "camp-wake") ||
        s.session.logic ().m_doing != Doing::on_foot ())
      return;
    const std::vector<mov::Trunk> near =
      s.ground.trunks.gather (s.spawn, 700.0f * u::m);
    // Under open sky, so there are stars to lie and look at.
    m_state.camp.site = nearest_hammock_site (
      near, s.spawn, s.ground.elevation_field (), 60.0f * u::m);
    if (!m_state.camp.site) {
      std::cerr << "moppe: camp script: no two trees near the spawn "
                   "would take a hammock\n";
      return;
    }
    m_state.camp.wake = std::string_view (walk) == "camp-wake";
    const HammockSite& site = *m_state.camp.site;
    const position_t middle = hammock_middle (site);
    const direction_t across = hammock_across (site);
    // How near the nearest trunk stands to the walk in from a side.
    const auto clearance = [&] (int side) {
      meters_t least = 100.0f * u::m;
      const direction_t out_dir = side > 0 ? across : -across;
      for (const mov::Trunk& trunk : near) {
        const plan_displacement_t span = plan (trunk.root) - plan (middle);
        const displacement_t to = displacement (
          Vec3 (meters_value (x_of (span)), 0.0f, meters_value (z_of (span))));
        const meters_t out =
          dot (displacement_value (to), direction_value (out_dir)) * u::m;
        if (out < 1.0f * u::m || out > 9.0f * u::m)
          continue;
        least = std::min (least, (to - along (out_dir, out)).magnitude ());
      }
      return least;
    };
    m_state.camp.side = clearance (1) >= clearance (-1) ? 1.0f : -1.0f;
    position_t stand = moved (middle,
                              along (across, m_state.camp.side * 8.5f * u::m) +
                                along (hammock_along (site), 1.5f * u::m));
    stand = terrain::at_elevation (
      plan (stand), s.ground.elevation (plan (stand)) + 0.1f * u::m);
    const direction_t facing =
      flat_direction (stand, middle, unit_direction (Vec3 (0, 0, 1)));
    s.session.walker ().spawn (stand, facing);
    s.session.logic ().m_fp_eye = s.session.walker ().eye_position ();
    std::cerr << "moppe: camp script: two trees "
              << length (position_value (site.strap[1]) -
                         position_value (site.strap[0]))
              << " m apart, "
              << length (position_value (middle) - position_value (s.spawn))
              << " m from the spawn" << std::endl;
  }

  InputFrame WalkScripts::camp (const ScriptStage& s, seconds_t interval) {
    InputFrame input;
    WalkScriptState::Camp& script = m_state.camp;
    if (!script.site)
      return input;
    const HammockSite& site = *script.site;
    const Walker& walker = s.session.walker ();
    const seconds_t t = m_state.time;
    const seconds_t waited = t - script.since;
    const auto next = [&] {
      ++script.step;
      script.since = t;
    };
    // Turns toward `target` and walks until within `near` of it.
    const auto walk_to = [&] (const position_t& target, meters_t near) {
      const SteerReading reading = steer_toward (
        walker, target, 2.2f * u::rad / u::s, interval, input.look_yaw);
      if (reading.distance <= near)
        return true;
      const control_signal_t pace = 0.3f + 0.3f / u::m * reading.distance;
      input.drive = reading.ahead > 0.8f
                      ? std::min (0.8f * control_signal[one], pace)
                      : 0.0f * control_signal[one];
      return false;
    };
    position_t middle = hammock_middle (site);
    middle =
      terrain::at_elevation (plan (middle), s.ground.elevation (plan (middle)));
    const position_t fireside =
      moved (middle,
             along (hammock_across (site), script.side * 3.6f * u::m) -
               along (hammock_along (site), 0.6f * u::m));
    // The walker's gaze levels out as they go.
    input.look_pitch =
      turn_within (-0.12f * u::rad - s.session.logic ().m_look_pitch,
                   1.0f * u::rad / u::s,
                   interval);
    switch (script.step) {
    case 0:
      if (walk_to (middle, 0.45f * u::m))
        next ();
      break;
    case 1:
      if (waited > 0.7f * u::s) {
        input.hang_hammock = true;
        next ();
      }
      break;
    case 2:
      if (waited > 1.6f * u::s)
        next ();
      break;
    case 3:
      // The fire is laid a step ahead of where the walker stops.
      if (walk_to (fireside, 1.35f * u::m))
        next ();
      break;
    case 4:
      if (waited > 0.5f * u::s) {
        input.light_fire = true;
        next ();
      }
      break;
    case 5:
      if (waited > 4.0f * u::s)
        next ();
      break;
    case 6:
      if (walk_to (middle, 1.0f * u::m))
        next ();
      break;
    case 7:
      // E picks an edible mushroom first if one is at hand.
      if (s.session.logic ().m_camp.resting)
        next ();
      else if (fmod (waited, 0.9f * u::s) < interval + 1e-4f * u::s &&
               waited > 0.5f * u::s)
        input.use = true;
      break;
    default:
      if (script.wake && waited > 4.7f * u::s) {
        input.use = s.session.logic ().m_camp.resting;
        input.look_pitch = radians_t {};
        break;
      }
      // Lying there: after a look from outside, through their eyes,
      // gaze wandering a little over the sky.
      if (script.step == 8 && waited > 5.0f * u::s &&
          s.session.logic ().m_cam_mode == CAM_CHASE) {
        s.session.logic ().m_cam_mode = CAM_HELMET;
        s.renderer->reset_temporal_state ();
        next ();
      }
      input.look_pitch = 0.0f * u::rad;
      input.look_yaw = 0.10f * std::sin (seconds_value (waited) * 0.21f) *
                       u::rad / u::s * interval;
      input.turn =
        0.25f * std::sin (seconds_value (waited) * 0.9f) * control_signal[one];
      break;
    }
    return input;
  }

  InputFrame WalkScripts::step (const ScriptStage& s,
                                std::string_view script,
                                seconds_t interval) {
    const seconds_t t = m_state.time;
    m_state.time += interval;
    if (script == "shore:delivery" || script == "shore:return")
      return crossing_walk (s, m_state, interval, script == "shore:return");
    if (riga::reel::selected (script))
      return riga::reel::play (s, script, t, m_state.time);
    InputFrame input;
    static constexpr control_signal_t ahead = 1.0f * control_signal[one];
    static constexpr control_signal_t back = -1.0f * control_signal[one];
    static constexpr control_signal_t still = 0.0f * control_signal[one];
    static constexpr proportion_t held = 1.0f * proportion[one];
    static constexpr proportion_t let_go = 0.0f * proportion[one];
    // A key held from `at` for a tenth of a second.
    const auto press = [t, interval] (seconds_t at) {
      return t >= at && t < at + 0.1f * u::s + interval ? held : let_go;
    };
    if (script == "hola" && s.places.riga.hola) {
      // Past reception, around the lantern, along the showers to Sauna 01.
      constexpr int route[][2] { { 0, 9500 },       { -1200, 2300 },
                                 { -9600, 1400 },   { -9260, -3350 },
                                 { -10300, -5000 }, { -15000, -8000 } };
      auto& leg = m_state.hola_leg;
      const auto& site = *s.places.riga.hola;
      const auto* camera = environment ("MOPPE_WALK_CAMERA");
      const bool reserve = camera && std::string_view (camera) == "common";
      const auto& plot =
        reserve && t < 10.f * u::s && site.terraces && site.terraces->common
          ? *site.terraces->common
          : site.plot;
      const auto sauna = site.room (0);
      const auto& walker = s.session.walker ();
      const auto shot = [&] (displacement_t eye,
                             displacement_t target,
                             degrees_t lens) {
        s.cameras.insert ({ terrain::nearest_image (
                              plot.at, walker.position (), s.ground.period ()),
                            plot.world (eye) - plot.at,
                            plot.world (target) - plot.at,
                            { lens } });
      };
      constexpr auto m = u::m;
      if (reserve && t < 5.f * u::s)
        shot (displacement (26 * m, 2 * m, -80 * m),
              displacement ({}, 1 * m, {}),
              23.f * u::deg);
      else if (reserve && t < 10.f * u::s)
        shot (displacement (-14 * m, 6 * m, 7 * m),
              displacement ({}, {}, -20 * m),
              52.f * u::deg);
      else if (reserve || (camera && std::string_view (camera) == "bank")) {
        if (t < 5.f * u::s)
          shot (displacement (-30 * m, 21 * m, 36 * m),
                displacement (-3 * m, {}, -6 * m),
                48.f * u::deg);
        else if (t < 10.f * u::s)
          shot (displacement (-12 * m, 4 * m, -39 * m),
                displacement (-5 * m, 1 * m, -9 * m),
                44.f * u::deg);
        else if (t < 15.f * u::s)
          shot (displacement (-6 * m, 2 * m, 2 * m),
                displacement (-16 * m, 1.3f * m, -10 * m),
                51.f * u::deg);
        else
          shot (displacement (1 * m, 5 * m, 11 * m),
                displacement (-4 * m, 1 * m, -10 * m),
                52.f * u::deg);
      } else if (t < 2.5f * u::s && camera &&
                 std::string_view (camera) == "arrival")
        shot (
          displacement (-1.f * m, 1.6f * m, 28.f * m - t * (1.6f * m / u::s)),
          displacement (.4f * m, 1.45f * m, 18.f * m),
          52.f * u::deg);
      else if (t < 2.5f * u::s)
        shot (
          displacement (-16.f * m + t * (2.f * m / u::s), 37.f * m, 31.f * m),
          displacement ({}, {}, 1.f * m),
          49.f * u::deg);
      else if (leg == 0)
        shot (displacement (1.f * m, 1.9f * m, 20.6f * m),
              displacement (-2.1f * m, 1.5f * m, 15.f * m),
              52.f * u::deg);
      else if (leg == 1)
        shot (displacement (-2.f * m, 3.2f * m, 10.f * m),
              displacement (4.f * m, 1.f * m, 2.f * m),
              56.f * u::deg);
      else if (leg == 2)
        shot (displacement (-5.f * m, 6.4f * m, 9.f * m),
              displacement (-5.f * m, 1.f * m, -3.f * m),
              56.f * u::deg);
      else if (leg <= 4)
        shot (displacement (-7.4f * m, 3.25f * m, 1.2f * m),
              displacement (-9.7f * m, 1.f * m, -5.f * m),
              60.f * u::deg);
      else if (site.terraces)
        shot (
          plot.local (sauna.world (displacement (1.f * m, 1.8f * m, 2.f * m)),
                      {}),
          plot.local (sauna.world (displacement ({}, 1.2f * m, -1.f * m)), {}),
          68.f * u::deg);
      else
        shot (displacement (-16.f * m, 1.8f * m, -5.6f * m),
              displacement (-15.f * m, 1.2f * m, -8.f * m),
              68.f * u::deg);
      if (leg < std::size (route)) {
        constexpr auto mm = .001f * u::m;
        auto aim = site.plot.world (
          displacement (route[leg][0] * mm, {}, route[leg][1] * mm));
        if (site.terraces && leg >= 4)
          aim = leg == 4 ? site.terraces->landings[0] : sauna.at;
        const auto target =
          terrain::nearest_image (aim, walker.position (), s.ground.period ());
        const auto read = steer_toward (
          walker, target, 1.7f * u::rad / u::s, interval, input.look_yaw);
        if (read.distance < 550 * mm) {
          ++leg;
          input.use = leg == std::size (route);
          std::cerr << "moppe: Hola stop " << leg << " at " << seconds_value (t)
                    << " s\n";
        } else if (read.ahead > .9f && t > .5f * u::s)
          input.drive = ahead;
      }
      return input;
    }
    // At a place (stage_place_script), the walker stands and looks.
    if (script == "landing" || script == "sanctuary" || script == "farm" ||
        script == "waterpark" || script == "flume" || script == "school" ||
        script == "bunker" || script == "bed" || script == "indoors" ||
        script == "hens" || script == "byre" || script.starts_with ("bus-stop"))
      return input;
    // Before the farmhouse's door: in through it, a few steps into the
    // room, and a look round.
    if (script == "house") {
      if (t > 1.0f * u::s && t < 5.6f * u::s)
        input.drive = 0.84f * control_signal[one];
      if (t > 6.5f * u::s && t < 9.5f * u::s)
        input.look_yaw = 1.2f * u::rad / u::s * interval;
      return input;
    }
    // By the bus's door: on board.
    if (script == "bus-ride") {
      input.toggle_mount = press (0.5f * u::s) > 0.0f;
      return input;
    }
    if (script == "wagtail") {
      if (t > 1.65f * u::s && t < 3.15f * u::s)
        input.drive = ahead;
      return input;
    }
    if (script == "oystercatchers") {
      if (t > 1.6f * u::s && t < 5.f * u::s)
        input.drive = ahead;
      return input;
    }
    if (script == "swallows") {
      if (t > .85f * u::s && t < 2.1f * u::s)
        input.drive = ahead;
      return input;
    }
    if (script == "mallards") {
      if (t > 2.4f * u::s)
        input.drive = ahead;
      return input;
    }
    if (script == "eagle")
      return input;
    if (script == "great-tit") {
      if (t > 4.6f * u::s && t < 6.1f * u::s)
        input.drive = ahead;
      return input;
    }
    if (script == "sandpiper") {
      if (t > 2.f * u::s && t < 4.f * u::s)
        input.drive = ahead;
      return input;
    }
    if (script == "birds" || script == "cranes" || script == "murmuration") {
      if (script == "birds" && t > 1.4f * u::s && t < 3.4f * u::s)
        input.drive = ahead;
      return input;
    }
    if (script.starts_with ("animals")) {
      // Watch them graze a while, then walk up to them.
      input.drive = t > 14.0f * u::s && t < 30.0f * u::s ? ahead : still;
      return input;
    }
    if (script == "passenger") {
      input.toggle_mount = t < 1.1f * u::s && t + interval >= 1.1f * u::s &&
                           s.session.mount_within_reach () == Machine::caddy;
      return input;
    }
    if (script == "shore:home" || script == "shore:yard" ||
        script == "harbor" || script == "harbor:road") {
      const auto& yard = s.places.layout.boatyard;
      const bool fishing = script.starts_with ("harbor");
      if (fishing)
        log_shore_walk (s, t, interval);
      const auto* port = fishing ? visit_harbor (s.places.layout) : nullptr;
      if (fishing ? !port : !yard)
        return input;
      const auto& walker = s.session.walker ();
      const auto& pier = port ? port->jetty : yard->jetty;
      const auto& path = port ? port->walk : yard->path;
      const auto tip = moved (pier.root, pier.out, pier.length);
      const auto period = s.ground.period ();
      const SiteFrame bay { pier.root, pier.out };
      const auto offset = bay.local (walker.position (), period);
      const auto gap = length (plan (offset));
      auto aim = tip;
      if ((script == "shore:home" || script == "harbor:road") &&
          gap > 8.f * u::m &&
          (gap > pier.length + 2.f * u::m || z_of (offset) < meters_t {} ||
           abs (x_of (offset)) > pier.half_width))
        aim = at_height (along_trail (path, plan (walker.position ()), period),
                         meters_t {});
      const auto target =
        terrain::nearest_image (aim, walker.position (), s.ground.period ());
      const auto reading = steer_toward (
        walker, target, 1.8f * u::rad / u::s, interval, input.look_yaw);
      if (reading.ahead > .8f && reading.distance > 1.25f * u::m &&
          t > .8f * u::s)
        input.drive = ahead;
      if (std::fmod (seconds_value (t), 3.f) < seconds_value (interval))
        std::cerr << "moppe: yard walk " << seconds_value (t) << " s, "
                  << meters_value (gap) << " m from the bank\n";
      return input;
    }
    if (whole_round (script)) {
      const auto& day = s.places.layout.market;
      const auto trip = day ? outing (*day) : std::nullopt;
      if (!trip)
        return input;
      log_shore_walk (s, t, interval);
      auto& state = m_state.outing;
      const auto intent = trip->guide (s, state, t, input);
      if (intent.supper) {
        const auto early = script == "market:quick";
        supper_input (s,
                      trip->meal,
                      early ? "market:early" : "market:meet",
                      t - state.since + 1.18f * u::s,
                      interval,
                      input);
        if (!early && s.session.logic ().m_hospitality.carrying)
          input.drive = std::min (input.drive, trip->pace);
      } else if (intent.face || intent.walk) {
        const auto feet = s.session.walker ().position ();
        const auto period = s.ground.period ();
        const auto q = intent.face ? *intent.face
                                   : along_trail (*intent.walk,
                                                  plan (feet),
                                                  period,
                                                  1.05f * u::m,
                                                  intent.reverse);
        const auto target =
          terrain::nearest_image (at_height (q, {}), feet, period);
        const auto turn = steer_toward (s.session.walker (),
                                        target,
                                        2.67f * u::rad / u::s,
                                        interval,
                                        input.look_yaw);
        if (turn.ahead > .85f)
          input.drive = intent.pace;
      }
      return input;
    }
    if (script.starts_with ("market")) {
      market_camera (s, script, t);
      if (taking_lane (script) && s.places.layout.market) {
        log_shore_walk (s, t, interval);
        if (const auto* pair = in_garden (*s.places.layout.market))
          garden_input (
            s, *pair, script == "market:linger", t, interval, input);
        return input;
      }
      if (from_counter (script) && s.places.layout.market) {
        log_shore_walk (s, t, interval);
        if (const auto* trip = supper_walk (*s.places.layout.market))
          supper_input (s, *trip, script, t, interval, input);
        return input;
      }
      if (script == "market:lift" || script == "market:back") {
        const bool returning = script == "market:back";
        const auto tap = [&] (seconds_t at) {
          return t < at && t + interval >= at;
        };
        if (tap (1.38f * u::s) || tap (3.21f * u::s) ||
            tap ((returning ? 33.4f : 16.7f) * u::s) ||
            tap ((returning ? 65.7f : 30.7f) * u::s)) {
          using Verb = Affordance::Verb;
          Affordances list;
          market::offer_ride (list, s.session, s.around);
          const auto action = list.for_button (Button::use);
          const auto seat = list.for_button (Button::mount);
          input.toggle_mount =
            seat && (seat->verb == Verb::board_pickup ||
                     (seat->verb == Verb::leave_pickup &&
                      seat->moment == Affordance::Moment::step_down));
          input.use = action && (action->verb == Verb::await_driver ||
                                 action->verb == Verb::ride_ahead);
        }
        if (environment ("MOPPE_MARKET_TRACE") &&
            int (seconds_value (t) * 4.f) !=
              int (seconds_value (t + interval) * 4.f)) {
          const auto p = s.session.subject_position ();
          const auto& logic = s.session.logic ();
          std::cerr << "moppe: lift " << seconds_value (t) << " s, "
                    << (logic.m_doing == Doing::on_market_run () ? "riding"
                                                                 : "on foot")
                    << " at " << meters_value (x_of (p)) << " "
                    << meters_value (y_of (p)) << " " << meters_value (z_of (p))
                    << " on "
                    << seconds_value (market::phase (bus_time (logic))) << '\n';
        }
      }
      if (script != "market:guest" && script != "market:wait" &&
          script != "market:lookout")
        return input;
    }
    if (script == "shore:guest" || script == "market:guest" ||
        script == "market:wait" || script == "market:lookout") {
      const auto tap = [&] (seconds_t at) {
        return t < at && t + interval >= at;
      };
      const auto seated = s.session.logic ().m_camp.resting;
      if (tap (1.1f * u::s))
        input.use = bench_at_hand (s.session, s.around).has_value ();
      const bool watch = script == "market:wait" || script == "market:lookout";
      if (seated && watch && tap (4.38f * u::s)) {
        const auto list =
          affordances (s.session, s.ground.surface (), &s.around);
        const auto event = list.for_button (Button::use);
        input.use = event && event->verb == Affordance::Verb::wait_at_market;
      }
      if (watch && tap (5.f * u::s))
        std::cerr << "moppe: watching the market at "
                  << seconds_value (
                       market::phase (bus_time (s.session.logic ())))
                  << " s\n";
      if (seated && tap ((watch ? 19.5f : 8.f) * u::s))
        input.toggle_mount = true;
      if (tap (4.f * u::s) || tap (10.f * u::s) || (watch && tap (21.f * u::s)))
        std::cerr << "moppe: under the eave, seated " << seated << '\n';
      return input;
    }
    if (script == "shore:tree") {
      input.use = s.places.layout.tree_bench && t < 2.f * u::s &&
                  t + interval >= 2.f * u::s;
      return input;
    }
    if (script == "shore:mend" || script == "shore:visit") {
      if (!s.places.shore || !s.places.shore->jetty)
        return input;
      using Place = ShoreRepair::Place;
      const auto& pier = *s.places.shore->jetty;
      const auto& board = s.session.logic ().m_shore_repair;
      if (const auto* camera = environment ("MOPPE_WALK_CAMERA");
          camera && std::string_view (camera) == "mooring") {
        const auto tip = moved (pier.root, pier.out, pier.length);
        const auto up = unit_direction (Vec3 (0, 1, 0));
        s.cameras.insert ({
          .pivot = terrain::nearest_image (
            tip, s.session.walker ().position (), s.ground.period ()),
          .eye = along (pier.out, 3.1f * u::m) +
                 along (left_of (pier.out), -1.02f * u::m) +
                 along (up, .87f * u::m),
          .target = along (pier.out, -.43f * u::m) + along (up, .57f * u::m),
          .lens = { 44.f * u::deg },
        });
      }
      if (script == "shore:visit") {
        const SiteFrame site { pier.root, pier.out };
        const auto foot =
          site.local (s.session.walker ().position (), s.ground.period ());
        const bool fixed = board.place == Place::fastened;
        const auto left = pier.length - z_of (foot);
        if (t > .8f * u::s && left > (fixed ? .19f : .89f) * u::m)
          input.drive = ahead * (left < 1.25f * u::m ? .28f : .63f);
        if (std::fmod (seconds_value (t), 2.f) < seconds_value (interval))
          std::cerr << "moppe: return visit " << seconds_value (t) << " s, "
                    << (fixed ? "new tread" : "old gap") << ", "
                    << meters_value (left) << " m from end, "
                    << meters_value (y_of (foot)) << " m above deck\n";
        return input;
      }
      if (board.place == Place::loose) {
        input.use = t < 1.3f * u::s && t + interval >= 1.3f * u::s;
      } else if (board.place == Place::carried && t > 2.45f * u::s) {
        const auto goal = moved (pier.root, pier.out, pier.length);
        const auto reading = steer_toward (s.session.walker (),
                                           goal,
                                           1.8f * u::rad / u::s,
                                           interval,
                                           input.look_yaw);
        if (reading.distance <= .84f * u::m)
          input.use =
            s.session.walker ().velocity ().magnitude () < .05f * u::m / u::s;
        else if (reading.ahead > .8f)
          input.drive = ahead * .80f;
      }
      if (std::fmod (seconds_value (t), 2.f) < seconds_value (interval))
        std::cerr << "moppe: shore repair " << seconds_value (t) << " s, "
                  << (board.place == Place::fastened  ? "fixed"
                      : board.place == Place::carried ? "carried"
                      : board.place == Place::loose   ? "loose"
                                                      : "absent")
                  << " at " << meters_value (board.station) << " m\n";
      return input;
    }
    if (script == "shore:launch") {
      if (!s.places.shore || !s.places.shore->jetty)
        return input;
      const auto& pier = *s.places.shore->jetty;
      const auto& boat = s.session.boat ();
      const meters_t away = length (terrain::torus_offset (
        plan (pier.root), plan (boat.position ()), s.ground.period ()));
      if (s.session.logic ().m_doing == Doing::driving (Machine::boat)) {
        if (std::fmod (seconds_value (t), 3.f) < seconds_value (interval))
          std::cerr << "moppe: shore launch " << seconds_value (t) << " s, "
                    << meters_value (away) << " m from the bank\n";
        input.drive = ahead;
      } else if (away <= pier.length + 2.f * u::m && t > .5f * u::s) {
        const auto& walker = s.session.walker ();
        const auto goal = moved (pier.root, pier.out, pier.length);
        const auto reading = steer_toward (
          walker, goal, 1.8f * u::rad / u::s, interval, input.look_yaw);
        if (reading.distance < 1.5f * u::m &&
            s.session.mount_within_reach () == Machine::boat)
          input.toggle_mount = true;
        else if (reading.distance > .8f * u::m && reading.ahead > .8f)
          input.drive = ahead;
      }
      return input;
    }
    if (script == "shore" || script == "shore:trail" ||
        script == "shore:seat") {
      if (script == "shore:trail" && s.places.shore)
        log_shore_walk (s, t, interval);
      if (!s.places.shore || s.session.logic ().m_camp.resting)
        return input;
      const auto& seat = s.places.convivial.props[s.places.shore->seat];
      const auto& walker = s.session.walker ();
      auto aim = terrain::nearest_image (
        moved (seat.at, along (seat.forward, 0.75f * u::m)),
        walker.position (),
        s.ground.period ());
      const auto distance = length (plan (aim) - plan (walker.position ()));
      const bool follow = script == "shore:trail" && distance > 6.f * u::m;
      if (follow) {
        const auto p = along_trail (
          s.places.shore->trail, plan (walker.position ()), s.ground.period ());
        aim = terrain::nearest_image (
          at_height (p, meters_t {}), walker.position (), s.ground.period ());
      }
      if (script == "shore:trail" &&
          std::fmod (seconds_value (t), 20.f) < seconds_value (interval))
        std::cerr << "moppe: shore walk " << seconds_value (t) << " s, "
                  << meters_value (distance) << " m from the bench\n";
      const auto reading = steer_toward (
        walker, aim, 1.8f * u::rad / u::s, interval, input.look_yaw);
      if (!follow && reading.distance <= 1.35f * u::m)
        input.use = bench_at_hand (s.session, s.around).has_value ();
      else if (reading.ahead > 0.8f && t > 0.4f * u::s)
        input.drive = ahead;
      input.run = follow && distance > 20.f * u::m;
      return input;
    }
    if (script == "bench" || script == "shelter" || script == "steam") {
      // These actions toggle on an edge. Holding the key could put out
      // the new fire or send the traveller straight back to their seat.
      const auto tap = [t, interval] (seconds_t at) {
        return t < at && t + interval >= at;
      };
      if (script == "steam") {
        input.light_fire = tap (.1f * u::s) || tap (4.5f * u::s);
        input.use = tap (.6f * u::s) || tap (15.f * u::s);
      } else {
        input.use = tap (1.2f * u::s) || tap (13.f * u::s);
      }
      return input;
    }
    if (script == "camp" || script == "camp-wake")
      return camp (s, interval);
    if (script == "swim") {
      input.drive = t > 1.5f * u::s && t < 21.0f * u::s ? ahead : still;
      input.run = t > 9.0f * u::s && t < 11.3f * u::s;
      input.boost = t > 17.0f * u::s && t < 20.0f * u::s ? held : let_go;
      return input;
    }
    if (script == "fish") {
      // Cast, strike at the take, and cast again; with two fish in
      // the creel, turn from the water, light a fire, fry one, and eat.
      const Line& line = s.session.logic ().m_fishing.line;
      if (m_state.supper_since < 0.0f * u::s &&
          s.session.logic ().m_fishing.creel.kept () >= 2 && !line_out (line))
        m_state.supper_since = t;
      if (m_state.supper_since >= 0.0f * u::s) {
        const seconds_t since = t - m_state.supper_since;
        input.look_yaw =
          (since < 1.2f * u::s ? PI / 1.2f : 0.0f) * u::rad / u::s * interval;
        input.drive =
          since > 1.2f * u::s && since < 2.45f * u::s ? ahead : still;
        input.look_pitch =
          turn_within (-0.55f * u::rad - s.session.logic ().m_look_pitch,
                       1.0f * u::rad / u::s,
                       interval);
        input.light_fire = press (m_state.supper_since + 4.2f * u::s) > 0.0f &&
                           !s.session.logic ().m_camp.fire;
        input.use = press (7.5f * u::s + m_state.supper_since) > 0.0f ||
                    press (11.4f * u::s + m_state.supper_since) > 0.0f ||
                    (s.session.logic ().m_camp.pan.on &&
                     press (19.0f * u::s + m_state.supper_since) > 0.0f);
        return input;
      }
      input.look_pitch =
        turn_within (-0.2f * u::rad - s.session.logic ().m_look_pitch,
                     1.0f * u::rad / u::s,
                     interval);
      if (line_out (line))
        m_state.fish_rest = t;
      const seconds_t age =
        seconds_between (s.session.logic ().m_total_time, line.since);
      input.use = (!line_out (line) && t - m_state.fish_rest > 1.5f * u::s) ||
                  (line.phase == Line::Phase::biting && age > 0.4f * u::s);
      return input;
    }
    if (script == "boat-fish") {
      // Out from the shore, the engine stopped to drift, a look out
      // over the side, and a cast; strike at the take and land two.
      // Then cast again and open the throttle, which winds it in.
      const Line& line = s.session.logic ().m_fishing.line;
      const seconds_t age =
        seconds_between (s.session.logic ().m_total_time, line.since);
      if (t < 5.0f * u::s || m_state.boat_fish_off >= 0.0f * u::s) {
        input.drive = ahead;
        return input;
      }
      input.look_yaw =
        turn_within (1.25f * u::rad - s.session.logic ().m_look_yaw,
                     1.0f * u::rad / u::s,
                     interval);
      input.look_pitch =
        turn_within (0.3f * u::rad - s.session.logic ().m_look_pitch,
                     1.0f * u::rad / u::s,
                     interval);
      if (line_out (line))
        m_state.fish_rest = t;
      if (s.session.logic ().m_fishing.creel.kept () >= 2 &&
          line.phase == Line::Phase::waiting && age > 3.0f * u::s)
        m_state.boat_fish_off = t;
      input.use = (!line_out (line) && t - m_state.fish_rest > 1.5f * u::s &&
                   game::boat_drifting (s.session, s.around)) ||
                  (line.phase == Line::Phase::biting && age > 0.4f * u::s);
      return input;
    }
    // The mount key is a toggle, taken once a press.
    const auto tap = [t, interval] (seconds_t at) {
      return t >= at && t < at + interval;
    };
    if (script == "haul") {
      // Take up the rope, walk off with the tractor in tow, turning a
      // little, let go, and climb up.
      input.toggle_mount =
        tap (1.0f * u::s) || tap (12.5f * u::s) || tap (14.0f * u::s);
      input.drive = t > 1.6f * u::s && t < 11.5f * u::s ? ahead : still;
      input.look_yaw = (t > 4.0f * u::s && t < 8.0f * u::s ? 0.12f : 0.0f) *
                       u::rad / u::s * interval;
      return input;
    }
    if (script == "bump" || script == "trailer") {
      // Into the jeep, into the tractor or trailer, back off, and again.
      input.toggle_mount = tap (0.5f * u::s);
      input.drive = t > 1.0f * u::s && t < 4.2f * u::s    ? ahead
                    : t > 5.5f * u::s && t < 7.5f * u::s  ? back
                    : t > 8.0f * u::s && t < 11.0f * u::s ? ahead
                                                          : still;
      input.boost = (t > 4.2f * u::s && t < 5.5f * u::s) || t > 11.0f * u::s
                      ? held
                      : let_go;
      return input;
    }
    if (script == "eggs" && m_state.barn) {
      // Take three eggs from the nest boxes, walk out through the
      // doors and down the ramp into the yard, light a fire there,
      // fry them, and eat.
      const Walker& walker = s.session.walker ();
      const position_t feet = walker.position ();
      const auto steer = [&] (const position_t& goal, control_signal_t pace) {
        const SteerReading reading = steer_toward (
          walker, goal, 2.5f * u::rad / u::s, interval, input.look_yaw);
        input.drive = reading.ahead > 0.7f ? pace : still;
        return reading.distance;
      };
      if (m_state.supper_since >= 0.0f * u::s) {
        input.look_pitch =
          turn_within (-0.55f * u::rad - s.session.logic ().m_look_pitch,
                       1.0f * u::rad / u::s,
                       interval);
        input.light_fire = press (m_state.supper_since + 0.8f * u::s) > 0.0f &&
                           !s.session.logic ().m_camp.fire;
        input.use = press (4.0f * u::s + m_state.supper_since) > 0.0f ||
                    press (15.5f * u::s + m_state.supper_since) > 0.0f;
        return input;
      }
      if (s.session.logic ().m_basket.eggs < 3 && m_state.egg_leg == 0) {
        input.look_pitch =
          turn_within (-0.5f * u::rad - s.session.logic ().m_look_pitch,
                       1.0f * u::rad / u::s,
                       interval);
        // To the nearest box with an egg in it, and into it.
        std::optional<std::size_t> best;
        for (std::size_t k = 0; k < s.places.nests.size () &&
                                k < s.session.logic ().m_nests.size ();
             ++k)
          if (s.session.logic ().m_nests[k].eggs > 0 &&
              (!best || (s.places.nests[k].at - feet).magnitude () <
                          (s.places.nests[*best].at - feet).magnitude ()))
            best = k;
        if (!best)
          return input;
        const position_t front =
          moved (s.places.nests[*best].at,
                 along (s.places.nests[*best].out, 0.75f * u::m));
        if (game::egg_at_hand (s.session, s.around)) {
          steer (s.places.nests[*best].at, still);
          if (fmod (t, 0.9f * u::s) < interval + 1e-4f * u::s)
            input.use = true;
        } else {
          steer (front, 0.4f * control_signal[one]);
        }
        return input;
      }
      // Out through the doors, down the ramp, and into the yard.
      const Mat4& barn = *m_state.barn;
      const position_t legs[3] = {
        position (barn.transform_point (Vec3 (-1.0f, 0, 2.6f))),
        position (barn.transform_point (Vec3 (0.0f, 0, 7.0f))),
        position (barn.transform_point (Vec3 (-2.4f, 0, 10.1f))),
      };
      if (m_state.egg_leg == 0)
        m_state.egg_leg = 1;
      input.look_pitch =
        turn_within (-0.2f * u::rad - s.session.logic ().m_look_pitch,
                     1.0f * u::rad / u::s,
                     interval);
      if (steer (legs[m_state.egg_leg - 1], 0.6f * control_signal[one]) <
            0.6f * u::m &&
          ++m_state.egg_leg > 3)
        m_state.supper_since = t;
      return input;
    }
    if (script == "forage" || script == "supper") {
      // "supper" forages three mushrooms, walks a few steps on,
      // lights a fire, fries them, and eats.
      if (script == "supper" && m_state.supper_since < 0.0f * u::s &&
          s.session.logic ().m_basket.total () >= (m_supper_for_one ? 1 : 3))
        m_state.supper_since = t;
      if (m_state.supper_since >= 0.0f * u::s) {
        const seconds_t since = t - m_state.supper_since;
        // Give the hand time to lift the first cap clear of the moss.
        input.drive =
          (m_supper_for_one ? since >= 1.08f * u::s && since < 1.8f * u::s
                            : since < 2.5f * u::s)
            ? ahead
            : still;
        input.look_pitch =
          turn_within (-0.55f * u::rad - s.session.logic ().m_look_pitch,
                       1.0f * u::rad / u::s,
                       interval);
        input.light_fire = press (m_state.supper_since + 3.2f * u::s) > 0.0f &&
                           !s.session.logic ().m_camp.fire;
        input.use = press (6.5f * u::s + m_state.supper_since) > 0.0f ||
                    (s.session.logic ().m_camp.pan.on &&
                     press (18.0f * u::s + m_state.supper_since) > 0.0f);
        return input;
      }
      // Walk to the nearest mushroom, turning toward it, and pick it
      // once within reach; poisonous ones are left after one try.
      const Walker& walker = s.session.walker ();
      const position_t feet = walker.position ();
      const auto target =
        s.mushrooms.nearest (feet, 60.0f * u::m, m_state.forage_refused);
      // The supper walk heads straight for food. The forage walk also
      // shows what happens when trying to pick a fly agaric.
      if (script == "supper" && target &&
          !mushroom_edible (s.mushrooms.site (*target).kind)) {
        m_state.forage_refused.push_back (*target);
        return input;
      }
      if (target) {
        const position_t base = s.mushrooms.base_near (*target, feet);
        // Look yaw turns to the right.
        const SteerReading reading = steer_toward (
          walker, base, 2.5f * u::rad / u::s, interval, input.look_yaw);
        input.look_pitch =
          turn_within (-0.6f * u::rad - s.session.logic ().m_look_pitch,
                       1.0f * u::rad / u::s,
                       interval);
        const auto cap = s.mushrooms.within_reach (feet, walker.heading ());
        const bool reachable =
          cap &&
          (cap == target || mushroom_edible (s.mushrooms.site (*cap).kind));
        const control_signal_t pace = 0.3f + 0.3f / u::m * reading.distance;
        input.drive =
          !reachable && reading.ahead > 0.7f ? std::min (ahead, pace) : still;
        const seconds_t beat = fmod (t, 0.9f * u::s);
        if (reachable && beat < interval + 1e-4f * u::s) {
          input.use = true;
          if (!mushroom_edible (s.mushrooms.site (*cap).kind))
            m_state.forage_refused.push_back (*cap);
        }
      }
      return input;
    }
    if (script == "knivsta") {
      input.drive = t >= .9f * u::s && t < 4.6f * u::s ? ahead : still;
      return input;
    }
    if (script == "recovery:road") {
      // Room for a quiet breath before the effort and for the pulse
      // to come back down afterwards. Keep facing into the light.
      input.drive = t >= 4.3f * u::s && t < 10.f * u::s ? ahead : still;
      input.run = t >= 5.2f * u::s && t < 10.f * u::s;
      return input;
    }
    if (script == "feel") {
      // Clean launch, then relax the thumb and correct a little late.
      // Fixed noise in time keeps both takes on the same input trace.
      if (t < .3f * u::s || t >= 4.25f * u::s)
        return input;
      input.run = t >= .72f * u::s;
      input.drive = ahead;
      input.boost = press (1.4f * u::s);
      if (t >= 1.48f * u::s && t < 2.14f * u::s) {
        input.drive = (.24f + .035f * std::sin (seconds_value (t) * 29.f)) *
                      control_signal[one];
        if (t >= 1.68f * u::s)
          input.turn = (t < 1.92f * u::s ? .13f : -.08f) * control_signal[one];
      } else if (t >= 3.1f * u::s) {
        input.drive = back;
      }
      return input;
    }
    if (script == "gait" || script == "gait:pair" || script == "gait:road") {
      // A single continuous take, with both a running leap and a hop
      // from rest. Brake from a backstep before coming forward again.
      input.drive = t < .6f * u::s                          ? still
                    : t < 6.4f * u::s                       ? ahead
                    : t >= 10.1f * u::s && t < 10.9f * u::s ? back
                    : t >= 11.4f * u::s && t < 12.6f * u::s ? ahead
                                                            : still;
      input.run = t >= 3.1f * u::s && t < 6.4f * u::s;
      input.boost = std::max (press (4.65f * u::s), press (9.0f * u::s));
      if (t >= 7.0f * u::s && t < 8.2f * u::s)
        input.look_yaw = PI * u::rad / (1.2f * u::s) * interval;
      return input;
    }
    if (script == "orchard" && s.places.orchard.grove) {
      const auto& walker = s.session.walker ();
      const auto aim = OrchardCoast::ahead (walker.position ());
      steer_toward (walker,
                    at_height (aim, {}),
                    1.8f * u::rad / u::s,
                    interval,
                    input.look_yaw);
      input.drive = ahead;
      input.run = true;
      return input;
    }
    if (script == "walk") {
      input.drive = ahead;
    } else if (script == "run") {
      input.drive = ahead;
      input.run = true;
    } else if (script == "jump") {
      input.drive = ahead;
      input.run = true;
      // A jump every 1.6 s, each a fresh press.
      const seconds_t beat = fmod (t, 1.6f * u::s);
      input.boost = beat >= 1.0f * u::s && beat < 1.1f * u::s ? held : let_go;
    } else if (script == "turn" || script == "turn:road") {
      // Standing, a slow look aside that the head and chest follow,
      // a look round further that steps the feet round, and a quick
      // spin twice round that they step after; then a walk with a
      // sharp look aside, and a run swung round in an arc.
      const auto during = [t] (seconds_t from, seconds_t to) {
        return t >= from && t < to;
      };
      input.drive = during (12.0f * u::s, 20.0f * u::s) ? ahead : still;
      input.run = during (16.0f * u::s, 20.0f * u::s);
      input.look_yaw = (during (1.0f * u::s, 3.0f * u::s)     ? 0.5f
                        : during (4.5f * u::s, 5.5f * u::s)   ? 1.6f
                        : during (7.5f * u::s, 8.5f * u::s)   ? -4.0f * PI
                        : during (13.5f * u::s, 13.8f * u::s) ? -5.2f
                        : during (17.0f * u::s, 19.5f * u::s) ? 1.3f
                                                              : 0.0f) *
                       u::rad / u::s * interval;
      return input;
    } else {
      input.drive = t > 1.5f * u::s && t < 12.5f * u::s ? ahead : still;
      input.run = t > 5.0f * u::s && t < 11.0f * u::s;
      input.boost = std::max (press (8.0f * u::s), press (9.6f * u::s));
    }
    input.look_yaw =
      0.25f * std::sin (seconds_value (t) * 0.35f) * u::rad / u::s * interval;
    return input;
  }
}
