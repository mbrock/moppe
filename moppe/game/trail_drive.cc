#include <moppe/game/trail_drive.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace riding {
    using terrain::nearest_image;
    using terrain::Road;
    using terrain::torus_offset;
    constexpr auto epsilon = .001f * u::m;
    constexpr auto horizon = 72.f * u::m;

    // Distances are local to an edge. In particular a kilometre counter
    // never has to resolve centimetres at the far end of a long road.
    struct Cursor {
      const Road& line;
      std::size_t edge;
      meters_t s;
      plan_extent_t period;

      plan_displacement_t step () const {
        return line.points[edge + 1] - line.points[edge];
      }

      plan_direction_t tangent (bool forward) const {
        const auto v = step ();
        if (length (v) < epsilon)
          return plan_unit_direction (Vec2 (1, 0));
        return direction_of (forward ? v : -v);
      }

      plan_position_t near (plan_position_t ref) const {
        return nearest_image (
          line.points[edge] + along (tangent (true), s), ref, period);
      }

      // Move over the end of one segment. A route may be closed across
      // either boundary, and may have coincident consecutive vertices.
      bool next (bool forward) {
        const auto last = line.points.size () - 2;
        if ((forward ? edge == last : edge == 0) && !line.loop)
          return false;
        if (forward) {
          edge = edge == last ? 0 : edge + 1;
          s = {};
        } else {
          edge = edge == 0 ? last : edge - 1;
          s = length (step ());
        }
        return true;
      }

      meters_t move (meters_t distance, bool forward) {
        const auto start = distance;
        for (std::size_t i = 0; i < line.points.size (); ++i) {
          const auto left = forward ? length (step ()) - s : s;
          const auto d = std::clamp (left, meters_t {}, distance);
          s += forward ? d : -d;
          distance -= d;
          if (distance <= meters_t {} || !next (forward))
            break;
        }
        return start - distance;
      }

      // Reproject on nearby edges of this same line only. On a
      // self-crossing the current edge wins exact ties. Searches are
      // bounded by metres and by the number of segments in the line.
      meters_t closest (plan_position_t here, meters_t radius) {
        auto best = length (near (here) - here);
        auto index = edge;
        auto at = s;
        for (const bool forward : { true, false }) {
          Cursor c = *this;
          auto left = radius;
          for (std::size_t i = 1; i < line.points.size (); ++i) {
            const auto v = c.step ();
            const auto len = length (v);
            const auto reach = forward ? len - c.s : c.s;
            if (len >= epsilon) {
              const auto diff =
                torus_offset (line.points[c.edge], here, period);
              const auto d =
                dot (plan_value (diff), plan_value (c.tangent (true))) * u::m;
              c.s = forward
                      ? std::clamp (d, c.s, std::min (len, c.s + left))
                      : std::clamp (d, std::max (meters_t {}, c.s - left), c.s);
              const auto gap = length (c.near (here) - here);
              if (gap < best) {
                best = gap;
                at = c.s;
                index = c.edge;
              }
            }
            left -= reach;
            if (left <= meters_t {} || !c.next (forward))
              break;
          }
        }
        edge = index;
        s = at;
        return best;
      }
    };

    plan_displacement_t keep_right (plan_direction_t ahead, meters_t lane) {
      const auto& d = plan_value (ahead);
      return along (plan_unit_direction (Vec2 (-d.z (), d.x ())), lane);
    }

    // Look far enough ahead to roll off before a curve, rather than
    // braking once the handlebars are already turning. Estimate curvature
    // from chords, which smooths the individual vertices of a gravel track.
    void preview (Cursor c, bool forward, RoadLead& lead) {
      constexpr auto grip = 3.35f * u::m / u::s / u::s;
      constexpr auto slow = 2.8f * u::m / u::s / u::s;
      constexpr auto stride = 4.f * u::m;
      auto prev = lead.centre;
      auto last = lead.way;
      lead.end = {};
      for (int i = 0; i < 18; ++i) {
        const auto step = c.move (stride, forward);
        if (step < epsilon)
          break;
        const auto p = c.near (prev);
        if (length (p - prev) > epsilon) {
          const auto way = direction_of (p - prev);
          const auto bend = length (plan_value (way) - plan_value (last));
          if (bend > .015f) {
            const auto radius = stride / bend;
            const auto before = std::max (meters_t {}, lead.end - stride);
            const speed_t allowed = sqrt (grip * radius + 2.f * slow * before);
            lead.cruise = std::min (lead.cruise, allowed);
          }
          last = way;
        }
        prev = p;
        lead.end += step;
        if (step < stride)
          break;
      }
    }
  }

  bool RoadRide::selectable (const terrain::RoadSample& sample) {
    return sample.found && sample.kind == terrain::Road::Kind::Road &&
           sample.tier != terrain::WayTier::Trail &&
           sample.tier != terrain::WayTier::FaintPath &&
           abs (sample.across) <= sample.half_width + .25f * sample.shoulder;
  }

  std::optional<RoadRide> RoadRide::choose (const terrain::RoadNetwork& network,
                                            const terrain::RoadSurface& surface,
                                            plan_extent_t period,
                                            plan_position_t here,
                                            direction_t heading,
                                            plan_position_t click) {
    using namespace riding;
    const auto sample = surface.nearest (click);
    const auto link = surface.link (sample);
    if (!selectable (sample) || !link || link->road >= network.roads.size ())
      return {};
    const auto& road = network.roads[link->road];
    if (road.kind != Road::Kind::Road || link->first + 1 >= road.points.size ())
      return {};
    Cursor c { road, link->first, {}, period };
    if (length (c.step ()) < epsilon)
      return {};
    const auto offset = torus_offset (road.points[c.edge], click, period);
    c.s = std::clamp (dot (plan_value (offset), plan_value (c.tangent (true))) *
                        u::m,
                      meters_t {},
                      length (c.step ()));
    const auto to_click = c.near (here) - here;
    const auto way = plan_value (c.tangent (true));
    const auto on = dot (plan_value (to_click), way) * u::m;
    // A definite click up or down the road chooses that direction. On a
    // broadside approach take the direction closest to our current course.
    const auto forward =
      abs (on) > std::max (2.f * u::m, .21f * length (to_click))
        ? on > meters_t {}
        : dot (plan (direction_value (heading)), way) >= 0.f;
    // A broad carriageway has two lanes. A narrow forest track is
    // safest down the middle, clear of the soft shoulders.
    const auto lane =
      (sample.paved || road.loop || road.tier == terrain::WayTier::Highway) &&
          sample.half_width >= 2.85f * u::m
        ? std::min (1.72f * u::m, .45f * sample.half_width)
        : meters_t {};
    return RoadRide {
      link->road, c.edge, c.s, forward, sample.half_width, lane
    };
  }

  plan_position_t RoadRide::entry (const terrain::RoadNetwork& network,
                                   plan_extent_t period,
                                   plan_position_t here) const {
    const riding::Cursor c { network.roads[road], first, offset, period };
    return c.near (here) + riding::keep_right (c.tangent (forward), lane);
  }

  std::optional<RoadLead> RoadRide::follow (const terrain::RoadNetwork& network,
                                            plan_extent_t period,
                                            plan_position_t here,
                                            speed_t speed,
                                            bool fast) {
    using namespace riding;
    if (road >= network.roads.size () ||
        first + 1 >= network.roads[road].points.size ())
      return {};
    Cursor c { network.roads[road], first, offset, period };
    const auto across = c.closest (here, joined ? 12.f * u::m : horizon);
    if (!joined && across > half_width + 1.15f * u::m)
      return {};
    joined = true;
    first = c.edge;
    offset = c.s;
    RoadLead lead { .centre = c.near (here),
                    .way = c.tangent (forward),
                    .across = across,
                    .cruise = (fast ? 17.f : 11.f) * u::m / u::s };
    if (half_width < 2.3f * u::m)
      lead.cruise *= .76f;
    preview (c, forward, lead);
    const auto look =
      std::clamp (speed * .68f * u::s + 1.8f * u::m, 4.25f * u::m, 12.f * u::m);
    c.move (look, forward);
    lead.aim = c.near (here);
    if (lane > meters_t {}) {
      // Use the secant to ease the lateral offset through a vertex.
      const auto chord = lead.aim - lead.centre;
      const auto tangent =
        length (chord) > epsilon ? direction_of (chord) : lead.way;
      const auto shift = keep_right (tangent, lane);
      lead.centre += shift;
      lead.aim += shift;
    }
    return lead;
  }

  void RidePull::press (points_t px, points_t py) {
    *this = { .held = true, .x = px, .y = py };
  }

  void RidePull::release () {
    *this = {};
  }

  void RidePull::update (points_t px, points_t py, bool road, seconds_t dt) {
    if (!held)
      return;
    age += dt;
    until_plan -= dt;
    if (!dragging &&
        ((!road && age >= .19f * u::s) || hypot (x - px, y - py) > 7.f * u::pt))
      dragging = true;
  }

  bool RideSteering::drive (InputFrame& input,
                            const RideAim& aim,
                            speed_t speed,
                            seconds_t dt) {
    constexpr auto rolling = 1.5f * u::m / u::s;
    constexpr auto stop = 1.2f * u::m;
    constexpr auto braking = 3.25f * u::m / u::s / u::s;
    if (aim.stopping && aim.range < stop && speed < rolling)
      return false;
    const auto angle = radians_value (aim.angle);
    const auto corner = (aim.road ? 3.35f : 2.9f) * u::m / u::s;
    const auto tight = smoothstep (.105f, .74f, std::abs (angle));
    auto wanted =
      aim.cruise + (std::min (corner, aim.cruise) - aim.cruise) * tight;
    if (aim.stopping) {
      const speed_t limit =
        sqrt (2.f * braking * std::max (meters_t {}, aim.range - stop));
      wanted = std::min (wanted, limit);
    }
    const auto steer =
      std::clamp (angle * (aim.road ? 2.4f : 1.87f), -1.f, 1.f);
    const auto blend =
      smoothing_alpha (11.f / u::s, dt).numerical_value_in (one);
    turn += (steer * control_signal[one] - turn) * blend;
    input.following_path = true;
    input.turn = turn;
    // Below walking pace the same control would select reverse.
    input.drive = std::clamp (speed_value (wanted - speed) * .67f,
                              speed > rolling ? -1.f : 0.f,
                              1.f) *
                  control_signal[one];
    return true;
  }
}
