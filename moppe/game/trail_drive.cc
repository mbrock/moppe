#include <moppe/game/trail_drive.hh>

#include <moppe/game/animals.hh>
#include <moppe/game/rescue.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/pavement.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <tuple>

#include <box3d/math_functions.h>

namespace moppe::game {
  const RideStyle& ride_style (RidePace pace) {
    constexpr auto speed = u::m / u::s;
    constexpr auto accel = speed / u::s;
    // A faster rider carries more speed on broad bends, but takes the
    // same tight line at a junction. Brake later and roll on sooner.
    static constexpr RideStyle styles[] = {
      { .name = "Amble",
        .road = 8.f * speed,
        .cross_country = 5.f * speed,
        .drag = 10.f * speed,
        .lateral = 3.f * accel,
        .braking = 2.3f * accel,
        .recovery = 1.35f * accel },
      { .name = "Cruise",
        .road = 13.f * speed,
        .cross_country = 7.4f * speed,
        .drag = 14.f * speed,
        .lateral = 4.2f * accel,
        .braking = 3.f * accel,
        .recovery = 1.8f * accel },
      { .name = "Brisk",
        .road = 17.f * speed,
        .cross_country = 12.f * speed,
        .drag = 18.f * speed,
        .lateral = 5.2f * accel,
        .braking = 3.6f * accel,
        .recovery = 2.4f * accel },
    };
    return styles[static_cast<int> (pace)];
  }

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

    meters_t lane_width (meters_t half_width, bool paved) {
      return paved ? terrain::paved_lane_offset (half_width) : meters_t {};
    }

    std::pair<meters_t, meters_t> cross_section (const RoadRide& ride,
                                                 std::size_t edge) {
      if (!ride.route)
        return { ride.half_width, ride.lane };
      if (ride.route->water)
        return { 13.f * u::m, {} };
      const auto& road = ride.route->sections[edge];
      const auto width = road.tier == terrain::WayTier::Count
                           ? terrain::RoadFormation {}.half_width
                           : terrain::tier_spec (road.tier).half_width;
      return { width, lane_width (width, road.paved) };
    }

    // Survey each bend at the vertex itself. Sampling turns only at
    // fixed distances from the car split the same corner across two
    // chords and joined it again every four metres. The driver would
    // open the throttle and stamp on the brake several times a second.
    void bend_limit (Cursor c,
                     bool forward,
                     const RideStyle& style,
                     RoadLead& lead) {
      constexpr auto stride = RoadGuide::stride;
      meters_t distance {};
      for (std::size_t i = 1; i < c.line.points.size (); ++i) {
        const auto end = forward ? length (c.step ()) : meters_t {};
        distance += abs (end - c.s);
        if (distance > horizon)
          break;
        c.s = end;
        const auto at = c.line.points[c.edge + (forward ? 1 : 0)];
        const auto incoming = length (c.step ());
        auto in = c;
        if (!c.next (forward))
          break;
        auto out = c;
        // Chords on either side filter short kinks and repeated points.
        in.move (stride, !forward);
        out.move (stride, forward);
        const auto a = at - in.near (at);
        const auto b = out.near (at) - at;
        if (length (a) < epsilon || length (b) < epsilon)
          continue;
        const auto bend = length (plan_value (direction_of (a)) -
                                  plan_value (direction_of (b)));
        if (bend <= .015f)
          continue;
        // A succession of shallow turns describes a broad curve. Use
        // the local survey spacing for its radius, bounded by two
        // strides. Keep the conservative radius at sharp junctions.
        const auto span = std::clamp (
          (incoming + length (c.step ())) * .5f, stride, 2.f * stride);
        const auto radius =
          (span + (stride - span) * smoothstep (.18f, .52f, bend)) / bend;
        const auto before = std::max (meters_t {}, distance - stride);
        const speed_t allowed =
          sqrt (style.lateral * radius + 2.f * style.braking * before);
        lead.cruise = std::min (lead.cruise, allowed);
      }
    }

    void preview (Cursor c, const RoadRide& ride, RoadLead& lead) {
      constexpr auto stride = RoadGuide::stride;
      auto prev = lead.centre;
      lead.end = {};
      auto& guide = lead.guide;
      guide.at[0] = prev;
      guide.count = 1;
      std::array<meters_t, RoadGuide::capacity> lanes { ride.lane };
      while (guide.count < RoadGuide::capacity) {
        const auto step = c.move (stride, ride.forward);
        if (step < epsilon)
          break;
        const auto p = c.near (prev);
        lanes[guide.count] = cross_section (ride, c.edge).second;
        guide.at[guide.count++] = p;
        prev = p;
        lead.end += step;
        if (step < stride)
          break;
      }
      // Form the lane from centred secants. Offsetting each adjacent
      // edge independently would put a kink at every survey station.
      prev = guide.at[0];
      for (std::size_t i = 0; i < guide.count; ++i) {
        const auto next = std::min (i + 1, guide.count - 1);
        const auto chord = guide.at[next] - prev;
        prev = guide.at[i];
        if (lanes[i] > meters_t {})
          guide.at[i] += keep_right (
            length (chord) > epsilon ? direction_of (chord) : lead.way,
            lanes[i]);
      }
    }
  }

  plan_position_t RoadLead::ahead (meters_t distance) const {
    if (!guide.count)
      return centre;
    if (distance <= meters_t {})
      return guide.at[0];
    if (distance >= end || guide.count == 1)
      return guide.at[guide.count - 1];
    constexpr auto stride = RoadGuide::stride;
    const auto i = std::min (std::size_t (scalar_value (distance / stride)),
                             guide.count - 2);
    const auto before = float (i) * stride;
    const auto span = std::min (stride, end - before);
    const auto t = scalar_value ((distance - before) / span);
    return guide.at[i] + (guide.at[i + 1] - guide.at[i]) * t;
  }

  void RideBarriers::gather (const terrain::RoadSurface& surface,
                             plan_extent_t period,
                             plan_position_t here) {
    using namespace riding;
    m_spans.clear ();
    for (const auto rail : surface.guardrail_spans_near (here, horizon)) {
      const auto& posts = surface.guardrails ()[rail.run].posts;
      const auto p = posts[rail.post - 1].at;
      const auto a = nearest_image (p, here, period);
      m_spans.push_back ({ a, a + (posts[rail.post].at - p) });
    }
    // GroundPatch overlaps neighbouring parapets by 35 cm at each end.
    std::vector<terrain::RoadSurface::DeckPiece> sections;
    for (const auto segment : surface.bridge_segments_near (here, horizon))
      surface.append_deck (sections, segment, here);
    for (const auto& section : sections) {
      const auto& deck = section.deck;
      const auto half = deck.half_width + .3f * u::m;
      const auto a = plan (deck.a);
      const auto v = plan (deck.b) - a;
      if (length (v) < epsilon)
        continue;
      const auto tangent = direction_of (v);
      const auto overlap = along (tangent, .35f * u::m);
      for (const auto& edge : section.edges) {
        const auto part = section.clip (edge);
        if (!part)
          continue;
        const auto& rail = *part;
        const auto start =
          a + keep_right (tangent, static_cast<float> (rail.side) * half);
        m_spans.push_back (
          { start + v * rail.first.numerical_value_in (one) - overlap,
            start + v * rail.last.numerical_value_in (one) + overlap });
      }
    }
  }

  bool RideBarriers::clear (plan_position_t a,
                            plan_position_t b,
                            meters_t radius) const {
    // Includes both the beam's thickness and the end overlap.
    constexpr auto steel = .13f * u::m;
    const auto margin = radius + steel;
    const auto lo_x = std::min (x_of (a), x_of (b)) - margin;
    const auto hi_x = std::max (x_of (a), x_of (b)) + margin;
    const auto lo_z = std::min (z_of (a), z_of (b)) - margin;
    const auto hi_z = std::max (z_of (a), z_of (b)) + margin;
    const auto flat = [a] (plan_position_t p) {
      const auto d = plan_value (p - a);
      return b3Vec3 { d.x (), 0.f, d.z () };
    };
    for (const auto& [p, q] : m_spans) {
      if (std::min (x_of (p), x_of (q)) > hi_x ||
          std::max (x_of (p), x_of (q)) < lo_x ||
          std::min (z_of (p), z_of (q)) > hi_z ||
          std::max (z_of (p), z_of (q)) < lo_z)
        continue;
      const auto near = b3SegmentDistance ({}, flat (b), flat (p), flat (q));
      const auto gap = b3Distance (near.point1, near.point2) * u::m;
      // A bike already leaning against the rail can pull away from it.
      if (gap < margin && (near.fraction1 > 0.f || gap < steel))
        return false;
    }
    return true;
  }

  bool RoadRide::selectable (const terrain::RoadSample& sample) {
    return sample.found && sample.kind == terrain::Road::Kind::Road &&
           sample.tier != terrain::WayTier::Trail &&
           sample.tier != terrain::WayTier::FaintPath &&
           abs (sample.across) <= sample.half_width + .25f * sample.shoulder;
  }

  std::optional<RoadRide>
  RoadRide::along_road (const terrain::RoadNetwork& network,
                        const terrain::RoadSurface& surface,
                        plan_extent_t period,
                        plan_position_t here,
                        direction_t heading,
                        plan_position_t target) {
    auto ride = choose (network, surface, period, here, heading, here);
    if (!ride)
      return {};
    const riding::Cursor c {
      network.roads[ride->road], ride->first, ride->offset, period
    };
    const auto axis = plan_value (c.tangent (ride->forward));
    if (dot (axis, plan (direction_value (heading))) < .92f)
      return {};
    if (target != here) {
      const auto to = choose (network, surface, period, here, heading, target);
      if (!to || to->road != ride->road || to->forward != ride->forward ||
          dot (axis,
               plan_value (terrain::torus_offset (here, target, period))) < 1.f)
        return {};
    }
    return ride;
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
    const auto lane = lane_width (sample.half_width,
                                  sample.paved || road.loop ||
                                    road.tier == terrain::WayTier::Highway);
    return RoadRide {
      link->road, c.edge, c.s, forward, sample.half_width, lane
    };
  }

  std::optional<RoadRide>
  RoadRide::from_post (std::shared_ptr<const PostedRoute> route,
                       plan_extent_t period) {
    if (!route || !route->rideable () ||
        route->sections.size () + 1 != route->line.points.size ())
      return {};
    riding::Cursor c { route->line, 0, {}, period };
    // Aim into the selected branch instead of cutting back to the post.
    c.move (11.f * u::m, true);
    RoadRide ride { .first = c.edge,
                    .offset = c.s,
                    .route = std::move (route) };
    std::tie (ride.half_width, ride.lane) =
      riding::cross_section (ride, c.edge);
    return ride;
  }

  bool RoadRide::off_course (const RoadLead& lead) const {
    // At the start of a finite itinerary, 'across' includes the distance
    // ridden past the pin while braking for a U-turn. Allow that run-out
    // along the road, still giving back control for a jump off the side.
    const auto margin = half_width + 7.f * u::m;
    if (route && first == 0 && offset == meters_t {})
      return abs (lead.lateral) > margin || lead.across > 30.f * u::m;
    return lead.across > margin;
  }

  std::optional<RideReadout> RoadRide::readout () const {
    if (!route || first >= route->sections.size ())
      return {};
    const auto& sections = route->sections;
    const auto total = sections.back ().end;
    const auto start = first ? sections[first - 1].end : meters_t {};
    const auto at = joined
                      ? std::clamp (start + offset, start, sections[first].end)
                    : forward ? meters_t {}
                              : total;
    RideReadout out { .remaining = forward ? total - at : at,
                      .station = at,
                      .forward = forward };
    const auto& turns = route->junctions;
    using Junction = PostedRoute::Junction;
    using Turn = PostedRoute::Turn;
    const auto visit = [&] (Junction fork) {
      if (!forward) {
        std::swap (fork.exit, fork.back);
        if (fork.turn != Turn::straight)
          fork.turn = fork.turn == Turn::right ? Turn::left : Turn::right;
      }
      if (!out.fork)
        out.fork = fork;
      if (fork.turn == Turn::straight)
        return false;
      out.next = fork;
      out.next->distance = abs (fork.distance - at);
      return true;
    };
    if (forward) {
      auto next = std::ranges::upper_bound (turns, at, {}, &Junction::distance);
      while (next != turns.end () && !visit (*next))
        ++next;
    } else {
      auto next = std::ranges::lower_bound (turns, at, {}, &Junction::distance);
      while (next != turns.begin () && !visit (*--next)) {}
    }
    return out;
  }

  plan_position_t RoadRide::entry (const terrain::RoadNetwork& network,
                                   plan_extent_t period,
                                   plan_position_t here) const {
    const riding::Cursor c {
      route ? route->line : network.roads[road], first, offset, period
    };
    return c.near (here) + riding::keep_right (c.tangent (forward), lane);
  }

  RoadGuide RoadRide::preview_lane (const terrain::RoadNetwork& network,
                                    plan_extent_t period,
                                    plan_position_t here) const {
    if (!route && road >= network.roads.size ())
      return {};
    const auto& line = route ? route->line : network.roads[road];
    if (first + 1 >= line.points.size ())
      return {};
    const riding::Cursor c { line, first, offset, period };
    RoadLead lead { .centre = c.near (here), .way = c.tangent (forward) };
    riding::preview (c, *this, lead);
    return lead.guide;
  }

  plan_position_t RoadRide::approach (const terrain::RoadNetwork& network,
                                      plan_extent_t period,
                                      plan_position_t here,
                                      const RideBarriers& walls,
                                      meters_t radius) {
    using namespace riding;
    Cursor c {
      route ? route->line : network.roads[road], first, offset, period
    };
    if (beside) {
      // The tap may now be far behind the machine. Keep moving along
      // the same line, even through a junction or a loop seam.
      c.closest (here, horizon);
      c.move (13.f * u::m, forward);
      first = c.edge;
      offset = c.s;
      beside = false;
    }
    const auto aim = entry (network, period, here);
    if (walls.clear (here, aim, radius))
      return aim;

    // The tap selected the road and direction. When there is steel
    // between us, look up that verge for enough of an opening to turn
    // through. The ordinary route planner still has to reach the gap.
    c.closest (here, horizon);
    const auto side = keep_right (c.tangent (forward), half_width + 5.f * u::m);
    const auto right =
      dot (plan_value (side), plan_value (here - c.near (here))) >= 0.f;
    constexpr auto stride = 2.f * u::m;
    int window = 0;
    for (int i = 0; i < 30; ++i) {
      const auto centre = c.near (here);
      const auto d = c.tangent (forward);
      const auto verge = keep_right (d, half_width + 5.f * u::m);
      const auto target = centre + keep_right (d, lane);
      const auto outside = centre + (right ? verge : -verge);
      if (walls.clear (outside, target, radius)) {
        if (++window == 4)
          return target;
      } else {
        window = 0;
      }
      if (c.move (stride, forward) < epsilon)
        return aim;
    }

    // No suitable gap in sight. A normal A* to the original tap here
    // can ask for a hairpin back round a rail behind the bike. Instead
    // follow the verge for one more window, subject to all the same
    // clearance, grade and water checks.
    c.closest (here, horizon);
    c.move (32.f * u::m, forward);
    const auto verge =
      keep_right (c.tangent (forward), half_width + 3.f * u::m + radius);
    const auto next = c.near (here) + (right ? verge : -verge);
    if (length (next - here) < 12.f * u::m)
      return aim;
    first = c.edge;
    offset = c.s;
    beside = true;
    return next;
  }

  std::optional<RoadLead> RoadRide::follow (const terrain::RoadNetwork& network,
                                            plan_extent_t period,
                                            plan_position_t here,
                                            speed_t speed,
                                            RidePace pace,
                                            const RideBarriers& walls) {
    using namespace riding;
    if (!route && road >= network.roads.size ())
      return {};
    const auto& line = route ? route->line : network.roads[road];
    if (first + 1 >= line.points.size ())
      return {};
    Cursor c { line, first, offset, period };
    const auto across = c.closest (here, joined ? 12.f * u::m : horizon);
    std::tie (half_width, lane) = cross_section (*this, c.edge);
    if (!joined && (across > half_width + 1.15f * u::m ||
                    !walls.clear (here, c.near (here), .25f * u::m)))
      return {};
    joined = true;
    beside = false;
    first = c.edge;
    offset = c.s;
    const auto& style = ride_style (pace);
    RoadLead lead { .centre = c.near (here),
                    .way = c.tangent (forward),
                    .across = across,
                    .cruise = style.road };
    if (half_width < 2.3f * u::m)
      lead.cruise *= .76f;
    const auto& d = plan_value (lead.way);
    lead.lateral =
      dot (plan_value (here - lead.centre), Vec2 (-d.z (), d.x ())) * u::m;
    bend_limit (c, forward, style, lead);
    preview (c, *this, lead);
    const auto look =
      route && route->water
        ? std::clamp (
            speed * 1.6f * u::s + 8.f * u::m, 16.f * u::m, 25.f * u::m)
        : std::clamp (
            speed * .68f * u::s + 1.8f * u::m, 4.25f * u::m, 12.f * u::m);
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

  bool
  RoadLead::helm (InputFrame& input, radians_t angle, speed_t speed) const {
    if (end < 3.f * u::m)
      return false;
    // A jet needs thrust to turn. Keep the pump running through a bend
    // and take power off early enough to coast up to the landing.
    const auto pace = std::min (cruise, end / (3.5f * u::s));
    input.turn =
      std::clamp (4.f * radians_value (angle), -1.f, 1.f) * control_signal[one];
    const bool turning = end > 12.f * u::m && abs (angle) > .35f * u::rad;
    input.drive = std::clamp (.6f + .09f * speed_value (pace - speed),
                              turning ? .9f : .32f,
                              1.f) *
                  control_signal[one];
    if (!turning && end < 40.f * u::m && speed > pace + 1.f * u::m / u::s) {
      input.turn = {};
      input.drive = -1.f * control_signal[one];
    }
    input.following_path = true;
    return true;
  }

  grade_t riding_grade (Machine machine) {
    if (machine == Machine::bike || machine == Machine::jeep)
      return .4f * grade[one];
    if (machine_kind (machine).pedalled)
      return .18f * grade[one];
    return .3f * grade[one];
  }

  RideTap ride_tap (bool on_vehicle,
                    bool navigating,
                    meters_t distance,
                    speed_t speed) {
    if (navigating || speed > .42f * u::m / u::s)
      return on_vehicle || distance < 4.8f * u::m ? RideTap::stop : RideTap::go;
    return on_vehicle ? RideTap::get_off : RideTap::go;
  }

  meters_t RideStop::clearance (Machine machine) {
    const auto& kind = machine_kind (machine);
    auto width = .45f * u::m;
    for (const auto& b : kind.bumpers)
      width = std::max (width, abs (x_of (b.centre)) + b.radius);
    for (const auto& b : kind.towed_bumpers)
      width = std::max (width, abs (x_of (b.centre)) + b.radius);
    return width + .28f * u::m;
  }

  plan_position_t RideStop::aim (const RoadRide& ride,
                                 const RoadLead& lead,
                                 meters_t margin,
                                 bool deck) const {
    // Stay on the hard surface. A narrow bridge, a rail, a blocked
    // shoulder or a very short stop calls for braking in the lane.
    const auto chord = lead.aim - lead.centre;
    const auto look = length (chord);
    if (look < .1f * u::m)
      return lead.aim;
    auto target = lead.lateral;
    if (can_shift && !deck) {
      // Prefer the right as in RoadRide::follow. When we're already
      // well to the left never swerve across the opposite lane.
      const auto room = std::max (meters_t {}, ride.half_width - margin);
      const auto edge = lead.lateral < -.65f * u::m ? -room : room;
      const auto reach = look * .16f;
      target += std::clamp (edge - target, -reach, reach);
    }
    return lead.aim +
           riding::keep_right (direction_of (chord), target - ride.lane);
  }

  bool RideStop::slow (InputFrame& input,
                       speed_t forward,
                       seconds_t dt,
                       bool obstructed) {
    elapsed += dt;
    // The throttle control starts reversing below walking pace. Pass
    // the last couple of metres to the machine's dedicated brake.
    if (forward < 1.94f * u::m / u::s)
      return false;
    constexpr auto rate = 3.35f * u::m / u::s / u::s;
    const auto planned = std::max (speed_t {}, initial - rate * elapsed);
    const auto error = speed_value (forward - planned);
    const auto ease = smoothstep (0.f, .32f, seconds_value (elapsed));
    const auto effort = std::clamp (.36f + .38f * error, .07f, .94f);
    input.following_path = true;
    input.drive =
      -(obstructed ? 1.f : effort * (.32f + .68f * ease)) * control_signal[one];
    return true;
  }

  void RidePull::press (points_t px, points_t py) {
    *this = { .held = true, .x = px, .y = py, .aim_x = px, .aim_y = py };
  }

  void RidePull::release () {
    *this = {};
  }

  void RidePull::lift (PointTap tap) {
    if (locked)
      return;
    // Only an established pull arms the pair. Two taps from rest still run.
    if (!dragging || age < .32f * u::s) {
      release ();
      return;
    }
    lifted = tap;
    held = dragging = false;
  }

  bool RidePull::resume (PointTap tap, bool touch) {
    if (!lifted.repeated (tap, touch))
      return false;
    held = dragging = true;
    locked = first.repeated (tap, touch);
    first = tap;
    lifted = {};
    until_plan = {};
    return true;
  }

  speed_t RidePull::speed_for (RidePace style,
                               meters_t reach,
                               scale_factor_t size) const {
    // Keep a walking-speed band close by, then open up before the
    // pointer needs to reach the skyline in a low chase view.
    constexpr auto slack = 1.2f * u::m;
    constexpr auto full = 13.f * u::m;
    if (course)
      reach = length (*course);
    reach /= size.numerical_value_in (one);
    return ride_style (style).drag * smoothstep (meters_value (slack),
                                                 meters_value (full),
                                                 meters_value (reach));
  }

  void RidePull::update (points_t px, points_t py, bool road, seconds_t dt) {
    if (!held)
      return;
    age += dt;
    until_plan -= dt;
    if (locked)
      return;
    if (!dragging &&
        ((!road && age >= .19f * u::s) || hypot (x - px, y - py) > 7.f * u::pt))
      dragging = true;
    // Ease the ray rather than averaging two ground hits: at a skyline
    // those hits can be kilometres apart. Release pins the raw cursor.
    constexpr auto response = 12.f / u::s;
    const auto blend = smoothing_alpha (response, dt).numerical_value_in (one);
    aim_x += (px - aim_x) * blend;
    aim_y += (py - aim_y) * blend;
  }

  bool RidePull::plan_due (bool searching) {
    // Charge even a rejected pick. A fast sweep can interrupt a detour,
    // but never spend more than one pick per tracking interval.
    constexpr auto interval = 1.f * u::s / 20;
    constexpr auto patience = .1f * u::s;
    if (until_plan > seconds_t {} ||
        (searching && until_plan > -patience &&
         hypot (aim_x - x, aim_y - y) < 18.f * u::pt))
      return false;
    x = aim_x;
    y = aim_y;
    until_plan = interval;
    return true;
  }

  radians_t RidePull::face (radians_t angle, seconds_t dt) {
    constexpr auto rate = 4.6f * u::rad / u::s;
    const radians_t limit = rate * dt;
    if (dragging) {
      // When the hand passes behind the hiker, commit to the turn
      // instead of alternating between left and right at +/- pi.
      if (abs (angle) > 2.65f * u::rad &&
          ((angle < radians_t {}) != (last_turn < radians_t {})) &&
          last_turn != radians_t {})
        angle = -angle;
      angle *= smoothing_alpha (16.f / u::s, dt).numerical_value_in (one);
    }
    last_turn = std::clamp (angle, -limit, limit);
    return last_turn;
  }

  void RidePull::walk (InputFrame& input,
                       meters_t range,
                       radians_t angle,
                       bool fast) {
    // A long reach asks for a run. Bring the pointer close to walk
    // again. Keep the two thresholds apart so each stride and camera
    // adjustment cannot switch the gait back and forth.
    running =
      dragging && age >= .32f * u::s && range > (running ? 3.f : 5.5f) * u::m;
    input.run = input.run || fast || running;
    // Round a bend at a shorter stride. Turn on the spot only when
    // the cursor is well off to one side or behind us.
    const radians_t turn = abs (angle);
    input.drive = (1.f - smoothstep (.25f, 1.15f, radians_value (turn))) *
                  control_signal[one];
  }

  namespace riding {
    struct Footprint {
      meters_t reach = .8f * u::m, width = .45f * u::m;
      explicit Footprint (std::span<const Bumper> bumpers) {
        for (const auto& b : bumpers) {
          reach = std::max (reach, abs (z_of (b.centre)) + b.radius);
          width = std::max (width, abs (x_of (b.centre)) + b.radius);
        }
      }
    };
  }

  void RoadRide::overtake (RoadLead& lead,
                           const terrain::RoadNetwork& roads,
                           plan_extent_t period,
                           const MachineBody& self,
                           speed_t speed,
                           std::span<const MachineBody> traffic,
                           const RideBarriers& walls) {
    using namespace riding;
    const auto here = plan (self.position);
    const auto axis = plan_value (lead.way);
    const auto right = plan_value (spatial::right_of (lead.way));
    const Footprint own (machine_kind (self.machine).bumpers);
    const auto settled = abs (lead.lateral - lane) < .35f * u::m;
    if (pass == Pass::returning && settled)
      pass = Pass::home;
    if (pass == Pass::home &&
        (traffic.empty () || !settled || self.towing || lane <= meters_t {} ||
         speed < 3.f * u::m / u::s ||
         dot (axis, plan (direction_value (self.forward))) < .98f))
      return;

    // Reserve the whole manoeuvre, including space to pull back in. Never
    // promote an apparent gap between two vehicles into a passing lane.
    constexpr auto clearance = .45f * u::m;
    const auto left = std::min (lane, half_width - own.width - .12f * u::m);
    const auto reserve = 4.f * u::m + .55f * u::s * speed;
    bool alongside = false;
    const MachineBody* leader = nullptr;
    meters_t run {};
    for (const auto& other : traffic) {
      if (abs (y_of (other.position) - y_of (self.position)) > 4.f * u::m ||
          length (plan (other.position) - here) > 60.f * u::m)
        continue;
      const auto delta = plan_value (plan (other.position) - lead.centre);
      const auto ahead = dot (axis, delta) * u::m;
      const auto across = dot (right, delta) * u::m;
      const auto motion = plan (velocity_value (other.velocity));
      const auto pace = dot (axis, motion) * u::m / u::s;
      const auto drift = dot (right, motion) * u::m / u::s;
      const Footprint body (other.bumpers.empty ()
                              ? machine_kind (other.machine).bumpers
                              : other.bumpers);
      const auto ends = own.reach + body.reach;
      const auto room = own.width + body.width + clearance;
      const auto in_lane = abs (across) < room;
      if (in_lane && ahead > -ends - reserve && ahead < ends + 2.f * u::m)
        alongside = true;
      if (!in_lane || ahead < ends + 2.f * u::m ||
          ahead > ends + 6.f * u::m + speed * 2.f * u::s || other.towing ||
          across + lane + left < room ||
          dot (axis, plan (direction_value (other.forward))) < .97f ||
          abs (drift) > .6f * u::m / u::s || pace < speed_t {})
        continue;
      // A downhill burst isn't a sustainable advantage. Equally, allow a
      // car already following to accelerate once the other lane opens.
      const auto passing = std::min (lead.cruise, speed + 5.f * u::m / u::s);
      if (passing - pace < 3.f * u::m / u::s)
        continue;
      const auto time = (ahead + ends + reserve) / (passing - pace);
      if (time > 9.f * u::s)
        continue;
      leader = &other;
      run = passing * (time + 1.6f * u::s) + 6.f * u::m;
    }
    const auto clear_run = [&] {
      if (!leader || left <= meters_t {})
        return false;
      // Look beyond our own run for opposing traffic, and behind for a
      // faster vehicle already overtaking us. Include crossing paths.
      const auto duration = run / std::max (speed, 3.f * u::m / u::s);
      for (const auto& body : traffic) {
        if (&body == leader)
          continue;
        const auto delta = plan_value (plan (body.position) - lead.centre);
        const auto motion = plan (velocity_value (body.velocity));
        const auto ahead = dot (axis, delta) * u::m;
        const auto across = dot (right, delta) * u::m;
        const auto end = ahead + dot (axis, motion) * u::m / u::s * duration;
        const auto side = across + dot (right, motion) * u::m / u::s * duration;
        const auto buffer = (body.towing ? 12.f : 7.f) * u::m;
        if (std::min (ahead, end) < run + buffer &&
            std::max (ahead, end - run) > -buffer &&
            std::min (across, side) < half_width - lane + 2.f * u::m &&
            std::max (across, side) > -half_width - lane - 2.f * u::m)
          return false;
      }
      if (const auto post = readout ();
          post && post->fork &&
          abs (post->fork->distance - post->station) < run)
        return false;
      Cursor c {
        route ? route->line : roads.roads[road], first, offset, period
      };
      const auto crossing = [&] (const auto& span) {
        return span.first <= c.edge && c.edge < span.last;
      };
      auto prev = here;
      for (meters_t d {}; d < run; d += RoadGuide::stride) {
        if (c.move (RoadGuide::stride, forward) < RoadGuide::stride ||
            cross_section (*this, c.edge).second < lane ||
            std::ranges::any_of (c.line.bridges, crossing) ||
            std::ranges::any_of (c.line.tunnels, crossing))
          return false;
        const auto centre = c.near (here);
        const auto tangent = c.tangent (forward);
        const auto next = centre + keep_right (tangent, -left);
        if (dot (axis, plan_value (tangent)) < .985f ||
            abs (dot (right, plan_value (centre - lead.centre)) * u::m + lane) >
              1.5f * u::m ||
            !walls.clear (prev, next, own.width))
          return false;
        prev = next;
      }
      return true;
    };
    if (pass == Pass::home) {
      if (alongside || !clear_run ())
        return;
      pass = Pass::out;
    } else if (pass == Pass::out && !alongside && !clear_run ()) {
      pass = Pass::returning;
    }
    // Limit the angle into either lane. Once abreast, stay out until
    // our rear bumper has cleared the other vehicle by a useful gap.
    const auto target = pass == Pass::out ? -left : lane;
    const auto shift = [&] (meters_t distance) {
      const auto reach = .19f * distance;
      const auto lateral =
        lead.lateral + std::clamp (target - lead.lateral, -reach, reach);
      return keep_right (lead.way, lateral - lane);
    };
    lead.aim += shift (length (lead.aim - lead.centre));
    // Carry the same steering slope onto the road and the corner map.
    // Don't promise a return to the lane until the rear bumper clears.
    for (std::size_t i = 0; i < lead.guide.count; ++i)
      lead.guide.at[i] += shift (float (i) * RoadGuide::stride);
  }

  std::optional<speed_t> traffic_limit (std::span<const MachineBody> others,
                                        Machine machine,
                                        position_t here,
                                        plan_position_t aim,
                                        speed_t speed,
                                        std::optional<TrafficLane> lane,
                                        AnimalCrossings crossings) {
    constexpr auto braking = 3.f * u::m / u::s / u::s;
    const auto target = aim - plan (here);
    if (length (target) < .05f * u::m)
      return {};
    const auto axis = plan_value (direction_of (target));
    const auto side = Vec2 (-axis.z (), axis.x ());
    const auto [nose, width] =
      riding::Footprint (machine_kind (machine).bumpers);
    const auto horizon = std::clamp (speed * speed / (2.f * braking) +
                                       speed * .42f * u::s + nose + 7.f * u::m,
                                     12.f * u::m,
                                     68.f * u::m);
    std::optional<speed_t> limit;
    const auto yield_to = [&] (meters_t ahead,
                               meters_t across,
                               meters_t radius,
                               speed_t pace,
                               speed_t lateral,
                               meters_t margin) {
      if (!(ahead > .05f * u::m && ahead < horizon))
        return;
      const auto room = width + radius + margin;
      // Check the interval around contact, not a single sample that can
      // miss a passing bus or a deer bounding across the track.
      const auto closing = std::max (speed - pace, 2.f * u::m / u::s);
      const auto dist = ahead - nose - radius;
      const auto enter = std::clamp (dist / closing, seconds_t {}, 2.f * u::s);
      const auto leave = std::clamp (
        (ahead + nose + radius) / closing, seconds_t {}, 2.4f * u::s);
      const auto a = across + lateral * enter;
      const auto b = across + lateral * leave;
      if (abs (across) > room &&
          (std::min (a, b) > room || std::max (a, b) < -room))
        return;
      const auto same_way = abs (lateral) < .32f * abs (pace);
      const auto leader = same_way ? std::max (speed_t {}, pace) : speed_t {};
      const auto gap = dist - 2.15f * u::m - .42f * u::s * speed;
      speed_t safe =
        sqrt (leader * leader + 2.f * braking * std::max (meters_t {}, gap));
      if (lane && leader > speed_t {}) {
        // Match speed at a time gap, not bumper to bumper. If the gap
        // has already closed, run slower than the leader to rebuild it.
        const auto spare = dist - 2.5f * u::m - 1.35f * u::s * speed;
        safe =
          std::min (safe, std::max (speed_t {}, leader + spare / (2.f * u::s)));
      }
      if (!limit || safe < *limit)
        limit = safe;
    };
    for (const auto& animal : crossings.animals) {
      if (animal.indoors ||
          abs (y_of (animal.position) - y_of (here)) > 3.f * u::m)
        continue;
      const auto delta = terrain::torus_offset (
        plan (here), plan (animal.position), crossings.period);
      const auto ahead = dot (axis, plan_value (delta)) * u::m;
      if (ahead <= meters_t {} || ahead >= horizon)
        continue;
      const auto across = dot (side, plan_value (delta)) * u::m;
      const auto radius = .5f * traits (animal.species).length;
      constexpr auto clearance = 1.f * u::m;
      if (abs (across) >
          width + radius + clearance + animal.speed * 2.4f * u::s)
        continue;
      const auto facing = plan_unit_direction (
        Vec2 (libm::sin (animal.heading), libm::cos (animal.heading)));
      yield_to (ahead,
                across,
                radius,
                dot (axis, plan_value (facing)) * animal.speed,
                dot (side, plan_value (facing)) * animal.speed,
                clearance);
    }
    for (const auto& body : others) {
      if (length (plan (body.position) - plan (here)) > horizon + 16.f * u::m)
        continue;
      const auto motion = plan (velocity_value (body.velocity));
      speed_t pace = dot (axis, motion) * u::m / u::s;
      speed_t lateral = dot (side, motion) * u::m / u::s;
      // Measure aligned traffic along the road, even on a bend.
      auto track = plan (here);
      auto right = side;
      auto margin = .37f * u::m;
      if (lane) {
        const auto& [ride, roads, period] = *lane;
        riding::Cursor c { ride.route ? ride.route->line
                                      : roads.roads[ride.road],
                           ride.first,
                           ride.offset,
                           period };
        const auto own =
          c.near (track) +
          riding::keep_right (c.tangent (ride.forward), ride.lane);
        const auto at = plan (body.position);
        const auto distance = c.closest (at, riding::horizon);
        const auto heading = plan (direction_value (body.forward));
        const auto alignment =
          dot (plan_value (c.tangent (ride.forward)), heading);
        // Keep the full sweep while merging or crossing. Once in lane,
        // allow for the part of our correction still to be made.
        const auto error = dot (side, plan_value (own - track)) * u::m;
        if ((abs (error) < .6f * u::m || ride.pass != RoadRide::Pass::home) &&
            distance < ride.half_width && std::abs (alignment) > .95f &&
            std::abs (dot (motion, Vec2 (-heading.z (), heading.x ()))) < .6f) {
          // The bus spans several edges. Its heading smooths those edges
          // over its length, so a vertex cannot swing its nose into our lane.
          const auto tangent = plan_unit_direction (
            normalized (alignment > 0.f ? heading : -heading));
          const auto way = plan_value (tangent);
          const auto offset = ride.lane - std::max (meters_t {}, error);
          track = c.near (at) + riding::keep_right (tangent, offset);
          right = Vec2 (-way.z (), way.x ());
          pace = dot (way, motion) * u::m / u::s;
          lateral = {};
          margin = .15f * u::m;
        }
      }
      const auto check = [&] (position_t centre, meters_t radius) {
        if (abs (y_of (centre) - y_of (here)) > radius + 1.65f * u::m)
          return;
        const auto relative = plan_value (plan (centre) - plan (here));
        const auto ahead = dot (axis, relative) * u::m;
        const auto across =
          dot (right, plan_value (plan (centre) - track)) * u::m;
        yield_to (ahead, across, radius, pace, lateral, margin);
      };
      const auto& kind = machine_kind (body.machine);
      for (const auto& b : body.bumpers.empty () ? kind.bumpers : body.bumpers)
        check (body.point (b.centre), b.radius);
      if (body.towing) {
        MachineBody trailer;
        trailer.position = body.towed_position;
        trailer.up = body.towed_up;
        trailer.forward = body.towed_forward;
        for (const auto& b : kind.towed_bumpers)
          check (trailer.point (b.centre), b.radius);
      }
    }
    return limit;
  }

  bool RouteProgress::stalled (meters_t range,
                               seconds_t dt,
                               radians_t angle,
                               speed_t speed) {
    // Count each improvement only once. A stuck wheel oscillating left
    // and right cannot keep the route alive. On foot only range changes.
    const auto error = abs (angle);
    const bool turning = error + .16f * u::rad < aligned;
    const bool slowing = speed + 1.f * u::m / u::s < slowest;
    if (turning || slowing)
      aligned = error;
    if (slowing)
      slowest = speed;
    if (turning || slowing || range + .1f * u::m < nearest) {
      nearest = range;
      idle = {};
    } else
      idle += dt;
    return idle > 2.5f * u::s;
  }

  bool
  RouteProgress::road_stalled (seconds_t dt, radians_t angle, speed_t speed) {
    // At walking speed a loaded bike can spend seconds turning back
    // toward a post. Rocking between two headings earns no extra time.
    if (speed >= .42f * u::m / u::s) {
      *this = {};
    } else if (abs (angle) + .16f * u::rad < aligned) {
      aligned = abs (angle);
      idle = {};
    } else {
      idle += dt;
    }
    return idle > 2.8f * u::s;
  }

  bool RideAim::arrived (speed_t speed) const {
    return stopping && range < scaled_by (1.2f * u::m, size) &&
           speed < 1.5f * u::m / u::s;
  }

  speed_t RideAim::stopping_speed () const {
    constexpr auto braking = 3.25f * u::m / u::s / u::s;
    return sqrt (2.f * braking *
                 std::max (meters_t {}, range - scaled_by (1.2f * u::m, size)));
  }

  bool RideSteering::drive (InputFrame& input,
                            const RideAim& aim,
                            speed_t speed,
                            seconds_t dt,
                            Machine machine) {
    constexpr auto rolling = 1.5f * u::m / u::s;
    if (aim.arrived (speed))
      return false;
    auto angle = radians_value (aim.angle);
    // Straight behind, a few centimetres of movement can flip the sign
    // of atan2. Keep the chosen direction while the target is astern.
    if (std::abs (angle) > 2.58f && angle * input_value (turn) < -.05f)
      angle = -angle;
    const auto bike =
      machine == Machine::bike || machine_kind (machine).pedalled;
    // A rolling U-turn needs more than the width of a forest bridge.
    // Stop straight, hold the rear brake and paddle round on the tyres.
    // Stay committed until the road is in front of us again.
    paddling = bike && aim.road && std::abs (angle) > (paddling ? .28f : 1.94f);
    if (paddling) {
      input.following_path = true;
      input.run = speed <= rolling || aim.rolling_back;
      input.drive = (input.run ? 0.f : -1.f) * control_signal[one];
      turn = speed > .88f * u::m / u::s || aim.cruise <= speed_t {}
               ? control_signal_t {}
               : std::copysign (1.f, angle) * control_signal[one];
      input.turn = turn;
      road_pace = 2.1f * u::m / u::s;
      return true;
    }
    const auto corner = (bike ? 3.15f : aim.road ? 3.35f : 2.9f) * u::m / u::s;
    // Let a hand-guided rider coast through small course corrections.
    // A tight bend, traffic or a stop still calls for immediate braking.
    const auto tight =
      smoothstep (aim.guided ? .24f : .105f, .74f, std::abs (angle));
    auto wanted =
      aim.cruise + (std::min (corner, aim.cruise) - aim.cruise) * tight;
    // Road targets include the end of the preview as a possible stop
    // even on open tarmac. Only brake for it inside stopping distance.
    bool braking_to_stop = false;
    if (aim.stopping) {
      const auto limit = aim.stopping_speed ();
      braking_to_stop = speed >= limit;
      wanted = std::min (wanted, limit);
    }
    // At the apex the next bend can still be tight. Accept a tighter
    // limit immediately but ease the power back on as the road opens.
    if (aim.road) {
      if (road_pace)
        wanted =
          std::min (wanted, *road_pace + ride_style (aim.pace).recovery * dt);
      road_pace = wanted;
    } else {
      road_pace.reset ();
    }
    // Ease the handlebars into a U-turn as the tyres slow down. A
    // gentle correction still gets enough lock to follow a bend. Going
    // straight to full lock under hard braking can pitch a bike over.
    auto lock = 1.f * control_signal[one];
    if (bike) {
      const auto ratio = scalar_value (corner / std::max (speed, corner));
      const auto sharp = smoothstep (.55f, 1.55f, std::abs (angle));
      lock *= .84f * std::lerp (std::sqrt (ratio), ratio * ratio, sharp);
    }
    const auto gain = aim.guided ? 1.55f : aim.road ? 2.4f : 1.87f;
    const auto steer =
      std::clamp (angle * gain * control_signal[one], -lock, lock);
    const auto blend = smoothing_alpha ((aim.guided ? 7.f : 11.f) / u::s, dt)
                         .numerical_value_in (one);
    turn += (steer - turn) * blend;
    input.following_path = true;
    input.turn = turn;
    // Below walking pace the same control would select reverse.
    // A small overshoot on a rolling road calls for coasting. Asking
    // even fractionally for reverse engages the service brakes.
    // When the bike rolls down a hill backwards, subtracting its speed
    // from a forward request can ask the rider to push further backwards.
    const bool backing = bike && aim.rolling_back;
    auto error = wanted - (backing ? speed_t {} : speed);
    if ((aim.road || aim.guided) && !braking_to_stop &&
        wanted > 3.f * u::m / u::s && error < speed_t {})
      error = std::min (speed_t {}, error + .35f * u::m / u::s);
    input.drive = std::clamp (speed_value (error) * .67f,
                              speed > rolling ? -1.f : 0.f,
                              1.f) *
                  control_signal[one];
    return true;
  }
}
