#include <moppe/environment.hh>
#include <moppe/game/cruise_camera.hh>
#include <moppe/game/route_moments.hh>
#include <moppe/game/trail_drive.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/runtime/decision.hh>
#include <moppe/shared/walker.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <variant>

namespace moppe::game {
  namespace {
    enum class Subject { driver, road, crossing, water, hills };

    struct Shot {
      Subject subject = Subject::road;
      int side = 0;
      bool operator== (const Shot&) const = default;
    };

    struct Prospect {
      bool open = false;
      bool water = false;
      meters_t relief {};
      bool operator== (const Prospect&) const = default;
    };

    struct Survey {
      seconds_t now {};
      bool manual = false;
      bool settled = false;
      bool bridge = false;
      std::array<Prospect, 2> views {};
      bool operator== (const Survey&) const = default;
    };

    using Turn = runtime::Decision<Survey, Shot>;

    // User input always wins, even halfway through holding a view.
    Turn::Rule driver () {
      for (;;) {
        const auto s = std::get<Survey> (co_yield Turn::begin ());
        if (s.manual)
          co_yield Turn::offer ({ Subject::driver });
      }
    }

    Turn::Rule navigation () {
      for (;;) {
        const auto s = std::get<Survey> (co_yield Turn::begin ());
        if (!s.settled)
          co_yield Turn::veto (
            [] (const Shot& shot) { return shot.side != 0; });
      }
    }

    // Hold one composition through brief gaps in the view. After it
    // ends, spend time looking down the road before taking another.
    // This thread observes every election, including the ones it loses.
    Turn::Rule compose () {
      Shot held;
      seconds_t finish {}, last_clear {}, rest {};
      for (;;) {
        const auto s = std::get<Survey> (co_yield Turn::begin ());
        Turn::Point bid { .wait = nxtrt::alternative<Shot> };
        if (held.side) {
          if (s.views[held.side > 0].open)
            last_clear = s.now;
          if (s.now < finish && s.now - last_clear < .5f * u::s)
            bid = Turn::offer (held);
          else
            rest = s.now + 8.f * u::s;
        }
        if (s.now < rest) {
          if (rest - s.now > 5.f * u::s)
            bid = Turn::veto ([] (const Shot& shot) { return shot.side != 0; });
          else
            bid = Turn::veto ([] (const Shot& shot) {
              return shot.side && shot.subject != Subject::crossing;
            });
        }
        const auto won = std::get<Shot> (co_yield std::move (bid));
        // A vetoed take also needs recovery. Otherwise a changing tangent
        // at the bridge entrance can send the camera straight across.
        if (held.side && !won.side && rest <= s.now)
          rest = s.now + 8.f * u::s;
        if (won.side && won != held) {
          finish =
            s.now + (won.subject == Subject::crossing ? 4.5f : 5.3f) * u::s;
          last_clear = s.now;
          rest = {};
        }
        held = won;
      }
    }

    Turn::Rule admire (Subject subject) {
      int last = 0;
      for (;;) {
        const auto s = std::get<Survey> (co_yield Turn::begin ());
        if (subject == Subject::crossing && !s.bridge)
          continue;
        int side = 0;
        meters_t best {};
        for (const int sign : { -1, 1 }) {
          const auto& view = s.views[sign > 0];
          if (!view.open ||
              (subject == Subject::hills ? view.relief < 12.f * u::m
                                         : !view.water))
            continue;
          const auto score = view.relief + (last == sign ? 0.f : 9.f) * u::m;
          if (!side || score > best) {
            side = sign;
            best = score;
          }
        }
        if (side) {
          const auto won =
            std::get<Shot> (co_yield Turn::offer ({ subject, side }));
          if (won.subject == subject)
            last = won.side;
        }
      }
    }

    Turn::Rule follow () {
      for (;;) {
        co_yield Turn::begin ();
        co_yield Turn::offer ({});
      }
    }

    Turn::Game shots () {
      Turn::Game game;
      game.add (driver ());
      game.add (navigation ());
      game.add (compose ());
      game.add (admire (Subject::crossing));
      game.add (admire (Subject::water));
      game.add (admire (Subject::hills));
      game.add (follow ());
      return game;
    }

    bool steady (const CruiseFrame& f) {
      if (!f.enabled || f.busy || !f.road || !f.road->joined || !f.lead ||
          f.speed < 4.5f * u::m / u::s ||
          abs (f.turn) > .27f * control_signal[one])
        return false;
      const auto& lane = *f.lead;
      // Restore the road before an upcoming bend, merge or destination.
      return lane.guide.count > 1 &&
             lane.end > f.speed * (2.9f * u::s) + 5.f * u::m &&
             lane.cruise + 2.2f * u::m / u::s > f.speed &&
             lane.across < f.road->half_width &&
             dot (plan_value (lane.way), plan (direction_value (f.heading))) >
               .967f;
    }

    radians_t sweep (bool bridge) {
      return (bridge ? 1.23f : .89f) * u::rad;
    }

    // Look out from where we will be when the camera swings round. Both
    // the boom behind the rider and the view in front need room. Check
    // the actual streamed trees, then the valley and distant skyline.
    Prospect look (const WorldGround& ground,
                   const CruiseFrame& f,
                   position_t from,
                   bool bridge,
                   int side) {
      const auto yaw = side * sweep (bridge);
      const auto gaze = unit_direction (normalized (yawed (
        Vec3 (plan_value (f.lead->way).x (), 0, plan_value (f.lead->way).z ()),
        yaw)));
      const auto lens = displacement (meters_t {}, 1.65f * u::m, meters_t {});
      const auto boom =
        along (gaze, -8.5f * u::m * f.zoom.numerical_value_in (one)) +
        displacement (meters_t {}, 2.4f * u::m, meters_t {});
      const auto& trees = ground.trunks;
      if (trees.cast_mover (f.at, lens, lens, .68f * u::m, boom) <
            1.f * proportion[one] ||
          trees.cast_mover (from, lens, lens, .68f * u::m, boom) <
            1.f * proportion[one] ||
          trees.cast_mover (
            from, lens, lens, 1.05f * u::m, along (gaze, 24.f * u::m)) <
            1.f * proportion[one])
        return {};

      const auto eye = y_of (from) + 4.f * u::m;
      auto horizon = -2.f * grade[one];
      Prospect view { .open = true };
      for (const int range : { 10, 23, 45, 90, 180, 380, 800 }) {
        const auto distance = float (range) * u::m;
        const auto p = plan (from) + plan (along (gaze, distance));
        const auto land = ground.elevation (p);
        const auto level = ground.still_water (p);
        const auto elevation =
          terrain::surface_elevation_value (std::max (land, level)) * u::m;
        const auto slope =
          scalar_value ((elevation - eye) / distance) * grade[one];
        if (range <= 23 &&
            (slope > .22f * grade[one] ||
             ground.generated.reading<map::forest_cover> (
               at_height (p, elevation)) > .65f * map::forest_cover[one]))
          return {};
        if (slope >= horizon - .025f * grade[one]) {
          if (range <= 180 && level - land > .18f * u::m)
            view.water = true;
          if (range >= 45)
            view.relief = std::max (view.relief, abs (elevation - y_of (from)));
        }
        horizon = std::max (horizon, slope);
      }
      return view;
    }

    void scout (Survey& s, const WorldGround& ground, const CruiseFrame& f) {
      const auto& roads = ground.generated.road_surface ();
      const auto way = f.lead->way;
      // Follow the very lane the rider sees, not the current tangent
      // extrapolated onto the verge as soon as the road starts to bend.
      const auto ahead = [&] (seconds_t time) {
        return f.lead->ahead (f.speed * time);
      };
      auto from = ahead (1.7f * u::s);
      for (const auto seconds : { 2.7f, 1.7f, .8f, 0.f }) {
        const auto at = ahead (seconds * u::s);
        const auto road = roads.nearest (at);
        if (!road.found || abs (road.across) > road.half_width + 1.f * u::m ||
            std::abs (dot (plan_value (road.direction), plan_value (way))) <
              .94f) {
          s.settled = false;
          return;
        }
        if (road.bridge && !s.bridge) {
          s.bridge = true;
          from = at;
        }
      }
      // Leave space for an imminent crossing instead of committing to a
      // distant hillside in the last clear seconds before it.
      if (!s.bridge && roads.nearest (ahead (4.4f * u::s)).bridge)
        return;
      const auto origin = ground.on_ground (from);
      for (const int side : { -1, 1 })
        s.views[side > 0] = look (ground, f, origin, s.bridge, side);
    }

    CruiseView pose (Shot shot, scale_factor_t zoom) {
      if (!shot.side)
        return {};
      const bool bridge = shot.subject == Subject::crossing;
      const auto yaw = sweep (bridge);
      const auto drop =
        (bridge ? 7.f : 13.f) + (zoom.numerical_value_in (one) - 1.f) * 13.f;
      return { shot.side * yaw, std::clamp (drop, 3.f, 19.f) * u::deg };
    }
  }

  struct CruiseCamera::Rules {
    Turn game { shots () };
    seconds_t now {}, quiet {}, next {}, changed {};
    seconds_t duration = 1.8f * u::s;
    scale_factor_t zoom {};
    Shot shot;
    CruiseView start, view;
    RouteMoments moments;
  };

  CruiseCamera::CruiseCamera () : m_rules (std::make_unique<Rules> ()) {}
  CruiseCamera::~CruiseCamera () = default;
  CruiseCamera::CruiseCamera (CruiseCamera&&) noexcept = default;
  CruiseCamera& CruiseCamera::operator= (CruiseCamera&&) noexcept = default;

  CruiseView CruiseCamera::update (const WorldGround& ground,
                                   const CruiseFrame& frame,
                                   seconds_t dt) {
    auto& r = *m_rules;
    dt = std::clamp (dt, seconds_t {}, .1f * u::s);
    r.now += dt;
    const bool zoomed = r.zoom != scale_factor_t {} && r.zoom != frame.zoom;
    r.zoom = frame.zoom;
    const bool manual = frame.manual || zoomed;
    if (manual || !steady (frame))
      r.quiet = manual ? -3.f * u::s : std::min (seconds_t {}, r.quiet + dt);
    else
      r.quiet += dt;
    // A planned trip keeps the road or channel in frame. Reserve the
    // old side glances for free cruising without an itinerary.
    static const bool plain = environment ("MOPPE_DEMO_PLAIN");
    const bool planned = !plain && frame.road && frame.road->route;
    const bool settled = !planned && r.quiet >= 3.f * u::s;
    // No world queries unless the rider has settled into a cruise.
    // Check interruptions every tick, scenery only four times a second.
    if ((settled && r.now >= r.next) || (!settled && r.shot.side)) {
      Survey s { .now = r.now, .manual = manual, .settled = settled };
      if (settled)
        scout (s, ground, frame);
      r.next = r.now + .25f * u::s;
      const auto next = r.game.choose (s);
      if (next != r.shot) {
        r.shot = next;
        r.changed = r.now;
        r.start = r.view;
        r.duration = (s.settled ? 1.8f : 1.05f) * u::s;
      }
    }
    if (manual) {
      r.start = r.view = {};
      return {};
    }
    if (planned && frame.enabled && frame.road->joined && frame.lead) {
      proportion_t goal {};
      if (!frame.busy && r.quiet >= seconds_t {} && frame.road->forward) {
        if (const auto read = frame.road->readout ())
          goal = r.moments.at (ground, frame.road->route, read->station) *
                 band (1.f * u::m / u::s, 5.f * u::m / u::s, frame.speed)
                   .numerical_value_in (one);
      }
      r.view.reveal +=
        (goal - r.view.reveal) *
        smoothing_alpha (2.f / u::s, dt).numerical_value_in (one);
    } else
      r.view.reveal = {};
    const auto target = pose (r.shot, r.zoom);
    const auto t =
      std::clamp (scalar_value ((r.now - r.changed) / r.duration), 0.f, 1.f);
    const auto blend = t * t * (3.f - 2.f * t);
    r.view.yaw = r.start.yaw + (target.yaw - r.start.yaw) * blend;
    r.view.lower = r.start.lower + (target.lower - r.start.lower) * blend;
    return r.view;
  }
}
