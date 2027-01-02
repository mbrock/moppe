#include <moppe/environment.hh>
#include <moppe/game/affordances.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/directions.hh>
#include <moppe/game/focus.hh>
#include <moppe/game/game.hh>
#include <moppe/game/hola_play.hh>
#include <moppe/game/irrigation_play.hh>
#include <moppe/game/pointing.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/step_out.hh>
#include <moppe/game/traffic.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/profile.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/point_tap.hh>
#include <moppe/shared/riga_walk.hh>

namespace moppe::game {
  namespace pointing_detail {
    // Survey the same diagonal the driver will take from the lane.
    constexpr auto peel_off = 14.f * u::m;
    constexpr auto focus_time = .395f * u::s;
    constexpr auto interaction_range = 55.f * u::m;

    Travel::Travel (Doing mode, const AvatarCustomization& avatar) {
      const bool foot = mode == Doing::on_foot ();
      size = foot ? avatar.scale () : avatar.vehicle_scale (mode.machine);
      radius = scaled_by (foot                            ? .43f * u::m
                          : mode.machine == Machine::bike ? .94f * u::m
                                                          : 1.55f * u::m,
                          size);
      // The held ray starts behind the traveller. It must reach beyond
      // the running threshold even when the camera pulls back for a giant.
      ray_limit =
        std::max (interaction_range, scaled_by (interaction_range, size));
      horizon = foot ? scaled_by (9.f * u::m, size)
                : machine_kind (mode.machine).medium == Medium::water
                  ? ray_limit
                  : scaled_by (30.f * u::m, size);
      // Resolve small gaps without extending the resident collision field.
      spacing =
        std::min (LocalRoute::stride, scaled_by (LocalRoute::stride, size));
    }

    meters_t gap (position_t a, position_t b) {
      return length (plan (a) - plan (b));
    }

    void Travel::detour (PointPlay& play,
                         position_t start,
                         position_t end,
                         position_t next,
                         meters_t reach,
                         bool guiding) const {
      const bool foot = play.mode == Doing::on_foot ();
      const auto distance = gap (start, end);
      // A detour can end well to one side of the direct chord. Keep
      // walking the checked leg during a replan, including on release,
      // unless the new aim takes us away from it or stops short.
      if (!play.road && !play.path.empty () &&
          gap (play.path.front (), next) > 10 * spacing) {
        const auto bend = play.path.back ();
        const auto leg = gap (start, bend);
        if (!foot || !play.pull.dragging || leg > distance ||
            gap (bend, end) + .5f * leg > distance)
          play.path.clear ();
      }
      // Reach sets the gait in body lengths, but running speed grows
      // with the square root of size. Search only a running approach
      // ahead, still aiming at the true pin rather than a tree on the way.
      if (foot && guiding) {
        const auto survey =
          9.f * u::m * std::sqrt (size.numerical_value_in (one));
        reach = std::max (reach, distance - survey);
      }
      play.search.begin (start, end, radius, reach, spacing);
    }

    position_t offset (position_t a, displacement_t d) {
      return a + quantity_cast<isq::position_vector> (d);
    }

    // Prefer the angler's own feet, then the first patch of bank they
    // can stand on in casting range. Leave room for the walker's last
    // step. Never send them out to stand where the float should land.
    std::optional<FishingSpot> fishing_bank (const WorldGround& ground,
                                             position_t feet,
                                             position_t water) {
      const auto d = plan (feet) - plan (water);
      const auto away = length (d);
      if (away <= .01f * u::m)
        return {};
      const auto dry = [&] (position_t p) {
        return y_of (p) >= terrain::surface_elevation_value (
                             ground.still_water (plan (p))) *
                               u::m -
                             .1f * u::m;
      };
      constexpr auto reach = longest_cast - .6f * u::m;
      constexpr auto near = shortest_cast + .6f * u::m;
      if (away >= near && away <= reach && dry (feet))
        return FishingSpot { feet };
      for (auto r = reach; r >= near; r -= .45f * u::m) {
        const auto next =
          ground.on_ground (plan (water) + d * scalar_value (r / away));
        if (dry (next))
          return FishingSpot { next };
      }
      return {};
    }

    // Trace back from the selected water to its near bank. The walker
    // stands on the dry side and reaches into the same patch of water.
    std::optional<Scoop> fill_at_bank (const WorldGround& ground,
                                       position_t feet,
                                       position_t water) {
      const auto to = plan (feet) - plan (water);
      const auto distance = length (to);
      if (distance < .1f * u::m)
        return {};
      const auto way = direction_of (to);
      auto wet = water;
      constexpr auto step = .45f * u::m;
      for (auto r = step; r < distance + step; r += step) {
        const auto spot = plan (water) + along (way, std::min (distance, r));
        const auto bank = ground.on_ground (spot);
        const auto level =
          terrain::surface_elevation_value (ground.still_water (spot)) * u::m;
        if (ground.frozen_water (spot))
          return {};
        if (level - y_of (bank) >= min_scoop_depth) {
          wet = at_height (spot, level);
          continue;
        }
        if (gap (feet, wet) <= max_scoop_reach - .3f * u::m)
          return Scoop { feet, wet };
        // Leave enough dry ground to slow down. On a narrow spit
        // there can be water just behind the first strip of land.
        for (const auto margin : { 2.2f * u::m, .8f * u::m }) {
          const auto back = spot + along (way, margin);
          const auto stand = ground.on_ground (back);
          const auto water = ground.still_water (back);
          if (y_of (stand) >= terrain::surface_elevation_value (water) * u::m)
            return Scoop { stand, wet };
        }
        return Scoop { bank, wet };
      }
      return {};
    }

    std::optional<position_t> stand_at_bank (const Subject& item) {
      if (const auto* spot = std::get_if<FishingSpot> (&item))
        return spot->bank;
      if (const auto* scoop = std::get_if<Scoop> (&item))
        return scoop->bank;
      return {};
    }

    bool camp_offer (const Subject& item,
                     position_t at,
                     const Affordance& a,
                     const GameSession& session,
                     const Surroundings& around) {
      using V = Affordance::Verb;
      if (a.verb == V::lie_down)
        return std::holds_alternative<HungBed> (item);
      const auto* fire = std::get_if<Campfire> (&item);
      if (fire && fire->kind == Campfire::cold_grill)
        return a.verb == V::light_fire && !a.refused && around.on_grill (at);
      if (a.verb != V::cook || a.moment != Affordance::Moment::ordinary ||
          !fire)
        return false;
      const auto lit = fire_at_hand (session, around);
      return lit && gap (*lit, at) < .15f * u::m;
    }

    // Closest point on the bare stem to this ray. Deliberately leave
    // the canopy and the ground between stems free for ordinary walks.
    struct TrunkPick {
      meters_t depth;
      proportion_t miss;
    };

    std::optional<TrunkPick> pick_trunk (const Lens& lens,
                                         direction_t ray,
                                         const mov::Trunk& tree,
                                         points_t slop) {
      if (tree.tree_index == mov::Trunk::no_tree)
        return {};
      const auto top = std::min (tree.clear, 4.8f * u::m);
      if (top < .25f * u::m)
        return {};
      const auto v =
        position_value (tree.root) - position_value (lens.camera.position);
      const auto& stem = direction_value (tree.axis);
      const auto& line = direction_value (ray);
      const auto c = dot (stem, line);
      const auto up =
        (c * dot (v, line) - dot (v, stem)) / std::max (.0001f, 1.f - c * c);
      const auto along_stem = std::clamp (up * u::m, .25f * u::m, top);
      const auto to = v + stem * meters_value (along_stem);
      const auto d = dot (to, line) * u::m;
      if (d <= .1f * u::m)
        return {};
      const auto reach = tree.radius + d * scalar_value (slop / lens.focal);
      const auto miss = length (to - line * meters_value (d)) * u::m;
      if (miss > reach)
        return {};
      return TrunkPick { d, scalar_value (miss / reach) * proportion[one] };
    }

    int pointed_partner (const Lens& lens,
                         points_t x,
                         points_t y,
                         const HammockTree& tree) {
      const auto ray = lens.ray (x, y);
      auto best = 1.f * proportion[one];
      int selected = -1;
      for (std::size_t i = 0; i < tree.partners.size (); ++i) {
        const auto& partner = tree.partners[i];
        const auto pick = pick_trunk (lens, ray, partner.tree, 13.f * u::pt);
        if (pick && pick->miss < best) {
          best = pick->miss;
          selected = int (i);
        }
      }
      return selected;
    }

    std::vector<HammockTie>
    partners (const WorldGround& ground, position_t at, std::uint32_t id) {
      return hammock_partners (
        ground.trunks.gather (at, 9.f * u::m), id, ground.elevation_field ());
    }

    grade_t route_grade (Doing doing) {
      return doing == Doing::on_foot () ? .77f * grade[one]
                                        : riding_grade (doing.machine);
    }

    // Sweep the same resident colliders as the walker, following the
    // ground in short chords so a ridge can't hide a rock behind it.
    bool clear (const WorldGround& ground,
                position_t a,
                position_t b,
                meters_t radius,
                grade_t grade_limit,
                scale_factor_t size) {
      const auto chord = std::min (1.f * u::m, scaled_by (1.f * u::m, size));
      const auto ford = scaled_by (.38f * u::m, size);
      // A wide vehicle's upper cap must never dip below its lower one.
      // Otherwise the survey treats a garage floor lip as a wall on exit.
      const auto axle = radius + scaled_by (.12f * u::m, size);
      const auto low = displacement (meters_t {}, axle, meters_t {});
      const auto high =
        displacement (meters_t {},
                      std::max (axle, scaled_by (1.25f * u::m, size)),
                      meters_t {});
      const int n = std::max (
        1, int (std::ceil (meters_value (gap (a, b)) / meters_value (chord))));
      const auto from = plan (a);
      for (int i = 1; i <= n; ++i) {
        const auto p = from + (plan (b) - from) * (float (i) / n);
        const auto next = ground.on_ground (p);
        // Water depth is measured from the river bed. On a bridge
        // the wheels and the pick ray both use the deck above it.
        const auto deep = [&] {
          if (ground.water_depth (p) <= ford || ground.frozen_water (p))
            return false;
          const auto road = ground.generated.road_surface ().nearest (p);
          return !road.bridge || abs (road.across) > road.half_width;
        };
        if (abs (y_of (next) - y_of (a)) >
              gap (next, a) * grade_limit.numerical_value_in (one) +
                scaled_by (.05f * u::m, size) ||
            deep () ||
            ground.trunks.cast_mover (a, low, high, radius, next - a) <
              1.f * proportion[one])
          return false;
        a = next;
      }
      return true;
    }

  }

  bool MoppeGame::can_point () const {
    if (!m_point.enabled || logic ().m_on_moon)
      return false;
    const auto doing = logic ().m_doing;
    if (doing == Doing::on_foot ()) {
      const auto room = m_places.city.room (session ().walker ().position ());
      if (room == AlpineCity::Room::pitch ||
          room == AlpineCity::Room::landing || room == AlpineCity::Room::vent ||
          room == AlpineCity::Room::suite ||
          room == AlpineCity::Room::skatepark ||
          session ().walker ().boarding ())
        return false;
    }
    return doing == Doing::on_foot () ||
           (doing.way == Doing::Way::driving &&
            machine_kind (doing.machine).medium != Medium::air);
  }

  bool MoppeGame::point_view () const {
    return m_pointer_free && can_point () && logic ().m_cam_mode == CAM_CHASE;
  }

  bool MoppeGame::pointer_free () const {
    if (m_ready && using_spyglass ())
      return false;
    if (m_ready && (m_heads_up.gallery.active || m_heads_up.map.expanded ()))
      return true;
    if (!m_ready || !m_point.enabled)
      return m_pointer_free;
    return point_view () || m_point.released;
  }

  bool MoppeGame::pointing () const {
    return m_ready && !logic ().m_game_over && play_plan ().pointing ();
  }

  void MoppeGame::pan_point (points_t dx, points_t dy) {
    auto& p = m_point;
    if (!p.view || !m_renderer || !session ().orbit)
      return;
    // Drag the ground under the cursor. Facing the horizon, fall back
    // to the scale at the hiker so a near-horizontal ray cannot fling it.
    const pointing_detail::Lens lens (*p.view, *m_renderer);
    if (lens.focal <= points_t {})
      return;
    const auto feet = session ().subject_position ();
    const auto height = y_of (p.view->position) - y_of (feet);
    const auto old_ray = lens.ray (p.x - dx, p.y - dy);
    const auto ray = lens.ray (p.x, p.y);
    const auto down = -direction_value (ray)[1];
    const auto before = -direction_value (old_ray)[1];
    const auto range = magnitude (displacement_t (p.view->position - feet));
    if (height > meters_t {} && std::min (down, before) > .14f) {
      const auto shift =
        plan (along (old_ray, height / before) - along (ray, height / down));
      const auto limit =
        range * scalar_value (hypot (dx, dy) / lens.focal) * 4.f;
      const auto size = length (shift);
      p.pan += size > limit ? shift * scalar_value (limit / size) : shift;
    } else {
      p.pan +=
        plan (along (lens.right, -range * scalar_value (dx / lens.focal)) +
              along (*session ().orbit,
                     range * scalar_value (dy / lens.focal) * 2.f));
    }
  }

  std::optional<PointTarget> MoppeGame::point_target (bool tracking) const {
    using namespace pointing_detail;
    if (!m_point.view || logic ().m_riga.yard.sliding)
      return {};
    const auto& state = logic ();
    const bool foot = state.m_doing == Doing::on_foot ();
    const bool afloat =
      !foot && machine_kind (state.m_doing.machine).medium == Medium::water;
    const auto& camp = state.m_camp;
    const auto& line = state.m_fishing.line;
    if (foot && !state.m_sauna.under_roof && !camp.resting &&
        !m_point.pull.dragging) {
      if (const auto* tag = m_scan.pick (m_point.x, m_point.y)) {
        PointTarget target { tag->at, tag->item };
        if (const auto* pair = std::get_if<HammockSite> (&*target.item);
            pair && camp.hung) {
          if (!same_hammock_trees (*pair, camp.hammock))
            return {};
          target.item = HungBed {};
        }
        return target_present (target) ? std::optional { target }
                                       : std::nullopt;
      }
    }
    const Lens lens (*m_point.view, *m_renderer);
    const auto eye = lens.camera.position;
    const auto ray = tracking
                       ? lens.ray (m_point.pull.aim_x, m_point.pull.aim_y)
                       : lens.ray (m_point.x, m_point.y);
    const auto ground = world_ground ();
    std::optional<PointTarget> hit;
    auto depth = interaction_range;
    const auto probe = [&] (meters_t d) {
      return offset (eye, along (ray, d));
    };
    // The cutaway still has solid walls. Resolve the visible floor in
    // cabin space before seeking a bank, tree or sign behind it. This
    // is also the plane a held pointer steers on, including upstairs.
    if (foot && state.m_sauna.under_roof && m_places.sauna) {
      namespace at = sauna_layout;
      const auto& room = state.m_sauna;
      if (room.busy ())
        return {};
      const auto loft = room.area == SaunaArea::loft;
      const auto& cabin = *m_places.sauna;
      const auto level =
        y_of (cabin.at) + (loft ? at::loft_level : meters_t {});
      const auto down = -direction_value (ray)[1];
      if (down <= .001f)
        return {};
      const auto t = (y_of (eye) - level) / down;
      if (t <= meters_t {} || t > interaction_range)
        return {};
      if (!m_point.pull.dragging)
        if (auto fixture = sauna_target (eye, ray, t))
          return fixture;
      if (camp.resting)
        return {};
      const auto hit_floor = probe (t);
      const auto q = cabin.local (hit_floor, ground.period ());
      const auto x = x_of (q), z = z_of (q);
      const auto lobby = room.area == SaunaArea::lobby;
      const auto wall = lobby ? at::east : at::partition;
      const auto start = lobby ? at::partition : -at::half_width;
      if (x <= start + .14f * u::m || x >= wall - .14f * u::m ||
          abs (z) >= at::half_depth - .14f * u::m)
        return {};
      return PointTarget { hit_floor, {} };
    }
    if (tracking) {
      // A ridge crossing the ray mustn't suddenly shorten the pull. Read
      // direction and reach on the rider's plane, then survey the ground.
      const auto here = session ().subject_position ();
      const auto down = -direction_value (ray)[1];
      const auto limit =
        Travel (state.m_doing, state.m_customization.avatar).ray_limit;
      const auto depth_on_plane =
        down > .001f
          ? std::clamp ((y_of (eye) - y_of (here)) / down, meters_t {}, limit)
          : limit;
      const auto at = plan (probe (depth_on_plane));
      return PointTarget { at_height (at, y_of (here)), {} };
    }
    // A sky ray can cross thousands of samples. Beyond interaction
    // range, reject clear air with the graded terrain, road profile
    // and water sheet. Keep the full collision query for nearby floors,
    // the last metre above a distant surface and the final bisection.
    const auto below = [&] (meters_t d, bool refine = false) {
      const auto p = probe (d);
      const auto xz = plan (p);
      const auto height = terrain::surface_elevation_point (y_of (p));
      const auto water = ground.still_water (xz);
      if ((foot || afloat) && height <= water)
        return true;
      if (!refine && d > interaction_range && height > water) {
        constexpr auto headroom = 1.f * u::m;
        const auto& roads = ground.generated.road_surface ();
        if (height - roads.ground (xz, ground.elevation (xz)) > headroom)
          return false;
      }
      return y_of (p) <= y_of (ground.on_ground (xz));
    };
    // Keep the close spacing at the player's feet. Farther out, sample
    // at roughly a pixel's footprint, all the way to the clip plane.
    const auto far = lens.camera.far_plane /
                     dot (direction_value (ray), direction_value (lens.ahead));
    constexpr auto near_step = .4f * u::m;
    constexpr auto far_step = 8.f * u::m;
    for (meters_t lo {}; lo < far;) {
      const auto step =
        std::clamp (lo / points_value (lens.focal), near_step, far_step);
      auto hi = std::min (lo + step, far);
      if (!below (hi)) {
        lo = hi;
        continue;
      }
      for (int i = 0; i < 8; ++i) {
        const auto mid = (lo + hi) * .5f;
        (below (mid, true) ? hi : lo) = mid;
      }
      hit = PointTarget { probe (hi), {} };
      // Distant ground mustn't enlarge object hit boxes or tree queries.
      depth = std::min (hi, interaction_range);
      break;
    }
    if (foot)
      if (const auto deck = m_places.riga_walk.hit (
            m_places.riga, ground.period (), eye, ray, depth)) {
        depth = *deck;
        hit = PointTarget { probe (depth), {} };
      }
    if (m_point.pull.dragging) {
      // The gesture already belongs to locomotion. A passing tree,
      // sign, fishing spot or rider cannot claim the release.
      if (!hit) {
        const Travel travel (state.m_doing, state.m_customization.avatar);
        hit = PointTarget { ground.on_ground (plan (probe (travel.ray_limit))),
                            {} };
      }
      return hit;
    }
    if (foot && m_places.sauna) {
      if (auto fixture = sauna_target (eye, ray, depth))
        return fixture;
      // A low-angle ray through the façade can otherwise catch a
      // water source or tree behind the house.
      const auto& room = state.m_sauna;
      if (room.view > .25f * proportion[one]) {
        const auto& cabin = *m_places.sauna;
        const auto local = cabin.local (eye, ground.period ());
        const auto front =
          dot (direction_value (ray), direction_value (cabin.forward));
        if (front < -.01f) {
          const auto at = (sauna_layout::half_depth - z_of (local)) / front;
          if (at > meters_t {} && at < depth) {
            const auto q = cabin.local (probe (at), ground.period ());
            if (x_of (q) >= -sauna_layout::half_width &&
                x_of (q) <= sauna_layout::east && y_of (q) >= meters_t {} &&
                y_of (q) < 3.8f * u::m)
              return {};
          }
        }
      }
    }
    if (foot && hit) {
      const auto mark = plan (hit->at);
      const auto level =
        terrain::surface_elevation_value (ground.still_water (mark)) * u::m;
      // The road deck and the ice sheet are both solid underfoot.
      const auto depth_here = level - y_of (ground.on_ground (mark));
      if (depth_here >= min_scoop_depth && !ground.frozen_water (mark)) {
        const auto aim = at_height (mark, level);
        // A ray into open water isn't a move to the bottom. Keep the
        // depth for picking boats and floats even with no bank in reach.
        if (depth_here >= fishing_depth)
          hit.reset ();
        const auto& walker = session ().walker ();
        // Don't trace a distant lake back to shore in half-metre steps.
        // A panned camera can be close to water but far from the walker.
        if (!line_out (line) && !camp.resting && !walker.swimming () &&
            (aim - eye).magnitude () <= interaction_range &&
            gap (walker.position (), aim) <= interaction_range) {
          const auto fill = state.m_canteen.state == Canteen::State::empty
                              ? fill_at_bank (ground, walker.position (), aim)
                              : std::nullopt;
          auto cast = depth_here >= fishing_depth
                        ? fishing_bank (ground, walker.position (), aim)
                        : std::nullopt;
          if (cast) {
            cast->fill = fill;
            hit = PointTarget { aim, *cast };
          } else if (fill)
            hit = PointTarget { fill->water, *fill };
        }
      }
    }
    // A small screen-space allowance makes even a single cap selectable.
    // Cap the angular reach of the mouse on short windows. Otherwise
    // a cap metres away from the ray can steal a click on the ground.
    constexpr auto finger = 22.f * u::pt;
    const auto slop =
      platform::touch_controls ()
        ? finger
        : std::clamp (.048f * lens.cy, 7.f * u::pt, 13.f * u::pt);
    auto best = 1.f * proportion[one];
    const auto offer = [&] (PointTarget target,
                            meters_t radius,
                            std::optional<position_t> centre = {}) {
      const auto at = centre.value_or (target.at);
      const auto delta = position_value (at) - position_value (eye);
      const auto d = dot (delta, direction_value (ray)) * u::m;
      if (d <= meters_t {} || d > depth + radius)
        return;
      const auto allowance =
        std::max (radius, d * scalar_value (slop / lens.focal));
      const auto score =
        scalar_value ((at - probe (d)).magnitude () / allowance) *
        proportion[one];
      if (score < best) {
        best = score;
        hit = target;
      }
    };
    if (!camp.resting && !afloat) {
      // Each plank points out sideways from the post. Test the actual
      // dimensions of the wood, always in the player's current image.
      const auto timber = m_signs.timber ();
      for (std::size_t i = 0; i < timber.size (); ++i) {
        const auto& post = timber[i];
        const auto base =
          terrain::nearest_image (post.foot, eye, ground.period ());
        if (gap (base, session ().subject_position ()) > scan_reach)
          continue;
        const PointTarget target { base,
                                   Signpost { i, m_signs.posts ()[i].guide } };
        for (const auto& board : post.arms) {
          const auto count =
            std::max (1,
                      int (std::ceil (
                        scalar_value (length (board.reach) / (.39f * u::m)))));
          for (int j = 0; j <= count; ++j) {
            const auto at = plan (base) + board.reach * (float (j) / count);
            offer (
              target, .32f * u::m, at_height (at, y_of (base) + board.height));
          }
        }
        // From the uphill approach the roof can hide every board.
        for (meters_t h = post.top; h > meters_t {}; h -= .5f * u::m)
          offer (target, .35f * u::m, at_height (plan (base), y_of (base) + h));
      }
    }
    if (!foot) {
      // A low camera can put the ground behind the helmet many metres
      // away. Include the driver and vehicle in the stop target itself.
      const auto body = session ().machine_body (state.m_doing.machine);
      const auto& kind = machine_kind (body.machine);
      const auto here =
        terrain::nearest_image (body.position, eye, ground.period ());
      const auto moving = m_point.road || !m_point.path.empty () ||
                          m_point.search.pending () || m_point.stopping;
      const speed_t speed = session ().subject_speed_kmh ();
      const PointTarget seat { .at = here,
                               .ride = ride_tap (true, moving, {}, speed) };
      const auto offer_part = [&] (displacement_t local, meters_t radius) {
        offer (
          seat,
          radius,
          terrain::nearest_image (body.point (local), eye, ground.period ()));
      };
      offer_part (kind.view.eye, .38f * u::m);
      offer_part (kind.view.eye * .56f, .52f * u::m);
      for (const auto& bumper : kind.bumpers)
        offer_part (bumper.centre, bumper.radius);
      if (hit && !hit->item && hit->ride == RideTap::go)
        hit->ride = ride_tap (false, moving, gap (hit->at, here), speed);
      return hit;
    }
    // A moving prop uses the live, painted offer. Do not pause a bite
    // or a toss to open a dial, and never walk through a busy pan.
    const auto instant =
      [&] (position_t at, meters_t radius, Affordance::Verb verb) {
        Affordance act { .verb = verb, .refused = true };
        if (const auto label = m_heads_up.hud.prompt_hit ();
            label && label->action && label->action->verb == verb)
          act = *label->action;
        offer ({ at, {}, act }, radius);
      };
    if (camp.resting) {
      if (state.m_riga.in_hot_room && m_places.riga.fukusima) {
        const auto& cabin = m_places.riga.fukusima->sauna;
        instant (terrain::nearest_image (
                   cabin.world (riga::stones), eye, ground.period ()),
                 .55f * u::m,
                 Affordance::Verb::visit_riga);
        instant (terrain::nearest_image (
                   cabin.world (riga::bucket), eye, ground.period ()),
                 .32f * u::m,
                 Affordance::Verb::visit_riga);
      }
      if (camp.has_bed () && camp.place_rest.kind == PlaceRest::Kind::none)
        instant (offset (hammock_middle (camp.active_bed ()),
                         displacement (Vec3 (0, -.62f, 0))),
                 1.1f * u::m,
                 Affordance::Verb::get_up);
      return hit && hit->in_hand ? hit : std::nullopt;
    }
    if (camp.pan.on) {
      const auto centre =
        offset (camp.pan.place, displacement (Vec3 (0, .48f, 0)));
      if (beside_pan (session ()))
        instant (centre, .48f * u::m, Affordance::Verb::cook);
      else
        offer ({ camp.pan.place, inspect_pan (camp.pan, state.m_total_time) },
               .55f * u::m,
               centre);
    }
    if ((line.phase == Line::Phase::waiting ||
         line.phase == Line::Phase::biting) &&
        !line.from_boat)
      instant (line.bobber, .43f * u::m, Affordance::Verb::tend_line);
    if (hit && hit->in_hand)
      return hit;
    const auto around = surroundings ();
    riga::targets (
      session (),
      around,
      eye,
      depth,
      [&] (position_t centre,
           position_t stance,
           meters_t radius,
           const Affordance& action) {
        if (auto choice = fixture_choice (around, action, centre))
          offer ({ .at = stance, .item = std::move (*choice) }, radius, centre);
        else
          offer ({ .at = stance, .fixture = action }, radius, centre);
      });
    if (camp.hung &&
        gap (eye, hammock_middle (camp.hammock)) < interaction_range) {
      // Pick the actual sagging cloth, including the gathers at a
      // long span's ends. A flat line through the middle misses both.
      const auto bed = hammock_outline (camp.hammock);
      const auto seat = bed.cloth[bed.cloth.size () / 2][1];
      for (std::size_t row = 0; row < bed.cloth.size (); row += 2)
        for (const auto& at : bed.cloth[row])
          offer ({ seat, HungBed {} }, .22f * u::m, at);
    }
    if (!camp.pan.on) {
      const bool food = food_for_pan (state);
      const auto around = surroundings ();
      if (around.grill && !grill_lit (camp, around)) {
        const Campfire grill { food, {}, Campfire::cold_grill };
        offer ({ *around.grill, grill },
               .72f * u::m,
               anchor_of (*around.grill, grill));
      }
      const auto hearth = [&] (position_t at,
                               proportion_t burn,
                               std::optional<std::size_t> beacon = {}) {
        if (burn <= .5f * proportion[one])
          return;
        const bool grill = around.on_grill (at);
        const Campfire fire { food,
                              beacon,
                              grill ? Campfire::hot_grill : Campfire::open };
        offer ({ at, fire }, .64f * u::m, anchor_of (at, fire));
      };
      hearth (camp.hearth, fire_burn (camp, state.m_total_time));
      for (const auto& peer : around.companions)
        if (peer.hearth_laid)
          hearth (peer.hearth, peer.fire_burn);
      const auto& sites = m_places.layout.sanctuaries;
      for (std::size_t i = 0;
           i < sites.size () && i < state.m_beacon_burn.size ();
           ++i)
        hearth (sites[i].hearth, state.m_beacon_burn[i], i);
    }
    const auto& avatar = logic ().m_customization.avatar;
    const auto stature = avatar.scale ().numerical_value_in (one);
    const auto self = offset (session ().walker ().position (),
                              displacement (Vec3 (0, 1.15f * stature, 0)));
    offer ({ self, Backpack {} }, .37f * u::m * stature);
    for_each_machine (
      session ().fleet (), [&] (Machine m, const Drivable auto&) {
        if (m == Machine::jeep && logic ().m_jeep_in_pickup)
          return;
        const auto& kind = machine_kind (m);
        const auto scale = avatar.vehicle_scale (m).numerical_value_in (one);
        const auto body = session ().machine_body (m);
        const auto near = [&] (displacement_t p) {
          return terrain::nearest_image (
            body.point (p * scale), eye, ground.period ());
        };
        const PointTarget door { near (kind.reach_from), m };
        offer (door, scale * u::m);
        for (const auto& bumper : kind.bumpers)
          offer (door, bumper.radius * scale, near (bumper.centre));
      });
    // A cap behind the hiker, under the cloth or behind a pan can be
    // closer to the centre of this ray than the visible object. Keep
    // the pack selectable as the camera settles after a pickup.
    if (hit && hit->item &&
        (std::holds_alternative<Backpack> (*hit->item) ||
         std::holds_alternative<HungBed> (*hit->item) ||
         std::holds_alternative<CookingPan> (*hit->item)))
      return hit;
    for (auto i : m_mushrooms.within (eye, interaction_range))
      offer ({ offset (m_mushrooms.base_near (i, eye),
                       displacement (Vec3 (0, .14f, 0))),
               Specimen { i, m_mushrooms.site (i).kind } },
             .25f * u::m);
    for (std::uint32_t i = 0;
         i < m_places.nests.size () && i < logic ().m_nests.size ();
         ++i)
      if (logic ().m_nests[i].eggs)
        offer ({ m_places.nests[i].at,
                 NestBox { i, int (logic ().m_nests[i].eggs) } },
               .33f * u::m);
    if ((!hit || (!hit->item && !hit->fixture)) && !camp.hung &&
        !line_out (line)) {
      // Only gather cells along the pick. Bearing trees are fairly thin,
      // so allow a little extra space, less than for the second strap.
      const auto midway = .5f * depth;
      const auto stems =
        ground.trunks.gather (probe (midway), midway + 1.f * u::m);
      const auto walker = session ().subject_position ();
      const auto sight = dot (position_value (walker) - position_value (eye),
                              direction_value (lens.ahead)) *
                         u::m;
      const auto ahead =
        dot (direction_value (ray), direction_value (lens.ahead));
      const mov::Trunk* first = nullptr;
      auto nearest = depth + .25f * u::m;
      for (const auto& tree : stems) {
        const auto pick = pick_trunk (lens, ray, tree, .45f * slop);
        // The adventure camera parts trunks in front of the walker.
        if (!pick || pick->depth > nearest ||
            (ahead > .8f && pick->depth * ahead < sight - .75f * u::m))
          continue;
        first = &tree;
        nearest = pick->depth;
      }
      if (first) {
        auto choices = partners (ground, first->root, first->tree_index);
        if (!choices.empty ())
          hit = PointTarget { first->point (1.45f * u::m),
                              HammockTree { first->tree_index,
                                            static_cast<render::ForestSpecies> (
                                              first->species),
                                            std::move (choices) } };
      }
    }
    return hit;
  }

  Carry MoppeGame::grab_target () const {
    const auto& p = m_point;
    const auto& s = session ();
    if (!p.view || !m_renderer || !pointing () || overlay_open () ||
        logic ().m_doing != Doing::on_foot () || s.carry.carried_by ||
        s.carry.load != Load::none || logic ().m_camp.resting ||
        logic ().m_sauna.busy () || logic ().m_sand.active ||
        logic ().m_camp.pan.on || line_out (logic ().m_fishing.line) ||
        logic ().m_fire_hose || s.hauling () || s.walker ().on_runners () ||
        s.walker ().swimming () || logic ().m_riga.water.armed ())
      return {};
    const pointing_detail::Lens lens (*p.view, *m_renderer);
    const auto feet = s.walker ().position ();
    // The first drag can arrive between the touch hold timer and this
    // simulation tick. Pick where the finger held, then steer where it is.
    const auto ray = p.pending_grab && platform::touch_controls ()
                       ? lens.ray (p.tap_x, p.tap_y)
                       : lens.ray (p.x, p.y);
    const auto size = s.walker ().scale ().numerical_value_in (one);
    auto best = lens.camera.far_plane;
    Carry result;
    const auto consider =
      [&] (Load kind, position_t at, meters_t radius, std::uint64_t peer = 0) {
        const auto reach =
          1.85f * u::m * size +
          (peer ? meters_t {} : radius * (1.f - std::min (1.f, size)));
        if ((at - feet).magnitude () > reach)
          return;
        const auto d = at - lens.camera.position;
        const auto depth =
          dot (displacement_value (d), direction_value (ray)) * u::m;
        const auto slop =
          (p.pad || platform::touch_controls () ? 14.f : 5.f) * u::pt;
        if (depth <= meters_t {} || depth >= best ||
            (d - along (ray, depth)).magnitude () >
              radius + depth * scalar_value (slop / lens.focal))
          return;
        const auto chest =
          displacement (meters_t {}, 1.1f * u::m * size, meters_t {});
        const mov::MoverScene scene (&world_ground ().trunks,
                                     s.physics ().id ());
        if (scene.cast_mover (feet,
                              chest,
                              chest,
                              .06f * u::m * std::min (1.f, size),
                              at - feet - chest) < 1.f * proportion[one])
          return;
        best = depth;
        result = { kind, peer, at - feet };
      };
    for (const auto& item : s.gear)
      if (!item.packed ())
        consider (item.kind, item.centre (), item.radius ());
    for (const auto& peer : m_company.snapshots ()) {
      if (!peer.walker || peer.mode != Doing::on_foot () ||
          peer.lying_down () || peer.place_rest_load > proportion_t {} ||
          peer.pan_on || peer.walker->rod || peer.walker->hose ||
          peer.walker->rope_end || peer.walker->runners.equipped () ||
          peer.walker->sitting > proportion_t {} ||
          peer.walker->holding_phone || peer.walker->swimming ||
          peer.walker->carry.load != Load::none ||
          peer.walker->carry.carried_by)
        continue;
      const auto guest = peer.customization
                           ? peer.customization->avatar.scale ()
                           : 1.f * scale_factor[one];
      if (y_of (companion_waist (guest)) > 1.16f * u::m * size)
        continue;
      for (const auto height : { .55f * u::m, 1.f * u::m, 1.43f * u::m })
        consider (Load::companion,
                  at_height (plan (peer.walker->position),
                             y_of (peer.walker->position) +
                               height * guest.numerical_value_in (one)),
                  .27f * u::m * guest.numerical_value_in (one),
                  peer.player);
    }
    return result;
  }

  void MoppeGame::grab (Carry target) {
    auto& p = m_point;
    p.pending_grab = p.orbiting = p.acknowledged = false;
    p.gripping = true;
    p.grip_age = {};
    p.cancel_route ();
    p.target.reset ();
    p.last_click = -1.f * u::s;
    m_live_input.clear_hands ();
    logic ().m_point_hold = {};
    logic ().m_point_hand = {};
    logic ().m_waving = {};
    logic ().m_point_dir = {};
    session ().carry = target;
  }

  bool MoppeGame::stow_grip () {
    auto& s = session ();
    for (auto& item : s.gear) {
      if (item.kind != s.carry.load)
        continue;
      b3Body_Disable (item.body);
      s.carry = {};
      m_point.gripping = false;
      return true;
    }
    return false;
  }

  void MoppeGame::follow_grip (InputFrame& input, seconds_t dt) {
    auto& p = m_point;
    auto& s = session ();
    auto& c = s.carry;
    if (p.pending_grab && (platform::touch_controls () ||
                           (p.pad_press && p.tap_age > .27f * u::s))) {
      const auto target = grab_target ();
      if (target.load != Load::none)
        grab (target);
    }
    if (!p.gripping)
      return;
    const auto drop = [&] {
      p.gripping = false;
      c = {};
    };
    if (c.load == Load::none || !p.view || !pointing () || overlay_open () ||
        logic ().m_doing != Doing::on_foot () || s.walker ().swimming () ||
        logic ().m_camp.resting || input.cycle_camera || input.use ||
        input.toggle_mount) {
      drop ();
      return;
    }
    p.grip_age += dt;
    if (c.peer) {
      const auto peers = m_company.snapshots ();
      const auto it =
        std::ranges::find (peers, c.peer, &CompanionSnapshot::player);
      if (!m_company.link || it == peers.end () || !it->walker ||
          it->mode != Doing::on_foot () ||
          (it->walker->carry.load != Load::none &&
           it->walker->carry.peer != m_company.link->player ()) ||
          (it->walker->position - s.walker ().position ()).magnitude () >
            2.5f * u::m * s.walker ().scale ().numerical_value_in (one)) {
        drop ();
        return;
      }
      const auto owner = it->walker->carry.carried_by;
      if (owner == m_company.link->player ())
        p.acknowledged = true;
      else if (owner || p.acknowledged || p.grip_age > 1.f * u::s) {
        drop ();
        return;
      }
      c.centre = companion_grip (s.walker ().facing (), s.walker ().scale ());
      input.run = false;
      input.boost = {};
    }
    input.point_hand = {};
    if (!c.peer && m_heads_up.adventure_button &&
        m_heads_up.adventure_button->contains (p.x, p.y))
      return;
    if (SteeringState::manual_control (input, logic ().m_doing))
      return;
    // Drag on the plane through the feet. A still pointer above the
    // picked object must not send the hiker walking after the camera.
    const pointing_detail::Lens lens (*p.view, *m_renderer);
    const auto ray = lens.ray (p.x, p.y);
    const auto feet = s.walker ().position ();
    const auto eye = lens.camera.position;
    const auto depth =
      (y_of (eye) - y_of (feet)) / std::max (.05f, -direction_value (ray)[1]);
    const auto aim =
      at_height (plan (eye) + plan (along (ray, depth)), y_of (feet));
    const auto distance = (aim - feet).magnitude ();
    const auto size = s.walker ().scale ().numerical_value_in (one);
    if (distance < .1f * u::m * size)
      return;
    const auto angle =
      -yaw_between (s.walker ().heading (), direction_of (aim - feet));
    s.walker ().turn_by (p.pull.face (angle, dt));
    if (hypot (p.x - p.tap_x, p.y - p.tap_y) > 8.f * u::pt &&
        distance > .8f * u::m * size)
      p.pull.walk (input, distance / size - .5f * u::m, angle, false);
  }

  std::optional<direction_t>
  MoppeGame::point_hand_aim (const std::optional<PointTarget>& hit) const {
    if (!m_point.view || !m_renderer)
      return {};
    const pointing_detail::Lens lens (*m_point.view, *m_renderer);
    const auto& walker = session ().walker ();
    const auto size = walker.scale ().numerical_value_in (one);
    const position_t shoulder = pointing_detail::offset (
      walker.position (), displacement ({}, 1.40f * u::m * size, {}));
    if (hit) {
      const displacement_t delta = hit->at - shoulder;
      if (delta.magnitude () > .15f * u::m * size)
        return direction_of (delta);
    }
    return lens.ray (m_point.x, m_point.y);
  }

  void MoppeGame::point_focus (FrameViewInput& input) const {
    if (const auto& from = m_point.from_dial) {
      const auto& camp = logic ().m_camp;
      if (camp.resting) {
        // The rest camera already moved the eye. Open the lens with it.
        const auto t = hammock_load (camp, logic ().m_total_time);
        const auto angle = from->field_of_view;
        input.capture_field_of_view =
          angle +
          (gameplay_field_of_view (input) - angle) * t.numerical_value_in (one);
      } else {
        // supper_camera blends forward from this very frame.
        input.selected_camera = *from;
        input.capture_field_of_view = from->field_of_view;
      }
      return;
    }
    if (m_point.focusing <= seconds_t {})
      return;
    const auto t =
      scalar_value (m_point.focusing / pointing_detail::focus_time);
    auto& camera = input.selected_camera;
    camera.field_of_view = gameplay_field_of_view (input);
    const auto blend = t * t * (3.f - 2.f * t);
    const auto start = camera.position;
    const auto shift = m_point.shoulder * blend;
    camera.position = pointing_detail::offset (start, shift);
    camera.eye_residual = eye_residual (start, shift, camera.position);
    const auto shot = close_up (camera,
                                m_point.subject,
                                input.aspect,
                                m_point.magnification,
                                blend * proportion[one]);
    camera = shot.camera;
    input.capture_field_of_view = camera.field_of_view;
    input.override_depth_of_field = shot.lens;
  }

  bool MoppeGame::interaction_present () const {
    const auto& p = m_point;
    if (logic ().m_doing != Doing::on_foot () &&
        (!p.target || !p.target->item ||
         !std::holds_alternative<Signpost> (*p.target->item) ||
         logic ().m_doing != p.mode))
      return false;
    return !p.target || target_present (*p.target);
  }

  std::optional<FixtureChoice>
  MoppeGame::fixture_choice (const Surroundings& around,
                             const Affordance& action,
                             position_t part) const {
    const auto& site = m_places.riga.hola;
    if (!site || action.verb != Affordance::Verb::visit_riga ||
        !hola::owns (action.activity))
      return std::nullopt;
    auto options = hola::uses (logic (), around, *site, action);
    if (options.size () < 2)
      return std::nullopt;
    FixtureChoice choice { hola::fixture_name (action), part, {}, {} };
    for (const auto& a : options)
      choice.labels.push_back (
        riga::label (logic ().m_riga, a, logic ().m_total_time));
    choice.options = std::move (options);
    return choice;
  }

  bool MoppeGame::target_present (const PointTarget& target) const {
    if (!target.item)
      return true;
    const auto& item = *target.item;
    if (const auto* spot = std::get_if<SaunaOffer> (&item)) {
      if (!m_places.sauna || logic ().m_on_moon)
        return false;
      const auto& room = logic ().m_sauna;
      const auto live =
        sauna_offer (spot->fixture, room.heat, room.area, room.seated);
      const auto local = m_places.sauna->local (
        session ().walker ().position (), places_period ());
      return local.magnitude () <= 15.f * u::m && spot->count == live.count &&
             spot->options == live.options;
    }
    if (const auto* fixture = std::get_if<FixtureChoice> (&item)) {
      if (fixture->options.empty () || logic ().m_camp.resting)
        return false;
      const auto live = fixture_choice (
        surroundings (), fixture->options.front (), fixture->part);
      return live &&
             std::ranges::equal (live->options,
                                 fixture->options,
                                 [] (const Affordance& a, const Affordance& b) {
                                   return a.same_offer (b);
                                 });
    }
    if (const auto* sign = std::get_if<Signpost> (&item)) {
      if (sign->guide &&
          sign->guide->riding != (logic ().m_doing != Doing::on_foot ()))
        return false;
      const auto posts = m_signs.posts ();
      return sign->post < posts.size () &&
             length (terrain::torus_offset (posts[sign->post].at,
                                            plan (target.at),
                                            world_ground ().period ())) <
               .2f * u::m &&
             pointing_detail::gap (session ().subject_position (), target.at) <=
               scan_reach + 2.f * u::m;
    }
    const auto& camp = logic ().m_camp;
    if (const auto* tree = std::get_if<HammockTree> (&item)) {
      if (camp.hung || camp.resting || line_out (logic ().m_fishing.line))
        return false;
      const auto live =
        pointing_detail::partners (world_ground (), target.at, tree->id);
      return !live.empty () &&
             std::ranges::all_of (tree->partners, [&] (const HammockTie& seen) {
               return std::ranges::any_of (live, [&] (const HammockTie& now) {
                 return seen.tree.tree_index == now.tree.tree_index &&
                        same_hammock_trees (seen.site, now.site);
               });
             });
    }
    if (const auto* site = std::get_if<HammockSite> (&item)) {
      const auto ground = world_ground ();
      return !camp.hung && !camp.resting &&
             hammock_site_at (ground.trunks.gather (target.at, 8.f * u::m),
                              target.at,
                              ground.elevation_field (),
                              site)
               .has_value ();
    }
    if (std::holds_alternative<HungBed> (item))
      return camp.hung && !camp.resting &&
             pointing_detail::gap (hammock_middle (camp.hammock), target.at) <
               .15f * u::m;
    if (const auto* meal = std::get_if<CookingPan> (&item))
      return camp.pan.on && !camp.resting && meal->placed == camp.pan.since &&
             pointing_detail::gap (camp.pan.place, target.at) < .15f * u::m;
    if (const auto* fire = std::get_if<Campfire> (&item)) {
      if (fire->kind == Campfire::cold_grill) {
        const auto around = surroundings ();
        return around.on_grill (target.at) && !grill_lit (camp, around);
      }
      const auto lit = [&] (position_t at, proportion_t burn) {
        return burn > .5f * proportion[one] &&
               pointing_detail::gap (at, target.at) < .15f * u::m;
      };
      if (fire->beacon) {
        const auto i = *fire->beacon;
        const auto& sites = m_places.layout.sanctuaries;
        return i < sites.size () && i < logic ().m_beacon_burn.size () &&
               lit (sites[i].hearth, logic ().m_beacon_burn[i]);
      }
      if (lit (camp.hearth, fire_burn (camp, logic ().m_total_time)))
        return true;
      for (const auto& peer : surroundings ().companions)
        if (peer.hearth_laid && lit (peer.hearth, peer.fire_burn))
          return true;
      return false;
    }
    if (std::holds_alternative<Scoop> (item) &&
        logic ().m_canteen.state != Canteen::State::empty)
      return false;
    if (pointing_detail::stand_at_bank (item))
      return !line_out (logic ().m_fishing.line) && !camp.resting &&
             !world_ground ().frozen_water (plan (target.at));
    if (const auto* cap = std::get_if<Specimen> (&item))
      return m_mushrooms.has_site (cap->site) &&
             !m_mushrooms.is_picked (cap->site) &&
             m_mushrooms.site (cap->site).kind == cap->kind;
    if (const auto* nest = std::get_if<NestBox> (&item))
      return nest->site < logic ().m_nests.size () &&
             logic ().m_nests[nest->site].eggs > 0;
    if (const auto* m = std::get_if<Machine> (&item)) {
      if (*m == Machine::jeep && logic ().m_jeep_in_pickup)
        return false;
      const auto here =
        terrain::nearest_image (session ().machine_body (*m).position,
                                target.at,
                                world_ground ().period ());
      return pointing_detail::gap (here, target.at) <
             machine_kind (*m).reach + 1.f * u::m;
    }
    return true;
  }

  void MoppeGame::pick_fruit (const Pack::Harvest& harvest) {
    if (pack_for (session (), world_ground (), surroundings ()).harvest !=
        harvest)
      return;
    auto& basket = logic ().m_basket;
    basket.harvested_trees.push_back (harvest.tree);
    if (harvest.goods == Pack::apple)
      ++basket.apples;
    else
      ++basket.blueberries;
  }

  // The illustrated stall and the controller's buyer dial both trade
  // one real item. A stale offer never pays out.
  void MoppeGame::sell_one (Pack::Goods goods) {
    auto& basket = logic ().m_basket;
    auto& creel = logic ().m_fishing.creel;
    switch (goods) {
    case Pack::mushroom: {
      if (basket.used >= basket.picked.size ())
        return;
      const auto id = basket.picked[basket.used];
      if (!m_mushrooms.has_site (id))
        return;
      auto& count = basket.count[int (m_mushrooms.site (id).kind)];
      if (count <= 0)
        return;
      --count;
      ++basket.used;
      break;
    }
    case Pack::fish:
      if (!creel.kept ())
        return;
      ++creel.used;
      break;
    case Pack::egg:
    case Pack::apple:
    case Pack::blueberries: {
      auto& count = goods == Pack::egg     ? basket.eggs
                    : goods == Pack::apple ? basket.apples
                                           : basket.blueberries;
      if (count <= 0)
        return;
      --count;
      break;
    }
    case Pack::goods_count:
      return;
    }
    logic ().m_coins += Pack::orders[goods].price;
  }

  void MoppeGame::open_pack (bool pad, Backpack page) {
    auto& p = m_point;
    p.cancel_route ();
    p.target.reset ();
    p.orbiting = false;
    m_live_input.clear ();
    p.hovering = false;
    m_letters.dismiss ();
    // Keep the stick-driven dial for controllers and for activities
    // that already own the pose (sleeping, fishing, carrying a load).
    if (!pad && !page.plan && !page.letter && !logic ().m_camp.resting &&
        !line_out (logic ().m_fishing.line) && !logic ().m_haul.active &&
        session ().carry.load == Load::none && !logic ().m_on_moon) {
      using Tab = CustomizerScreen::Tab;
      open_customizer (false, page.basket ? Tab::Basket : Tab::Backpack);
      return;
    }
    auto pack = pack_for (session (), world_ground (), surroundings ());
    pack.letters = m_letters.read ();
    m_interaction.show (page, std::move (pack));
    m_heads_up.wheel.offer (m_interaction.current (), pad);
    sync_pointer_capture ();
  }

  // Both the hammock and the pan choose their side from the eye at
  // the moment of the action. This can be metres off the usual orbit.
  void MoppeGame::use_dial_eye () {
    const auto& shot = *m_point.from_dial;
    session ().camera ().place (
      shot.position,
      pointing_detail::offset (shot.position,
                               along (shot.forward, 10.f * u::m)));
  }

  // A close hearth or hammock can take the shot straight from the
  // dial. Recheck the very same offer as a walker arriving from afar.
  bool MoppeGame::begin_camp_view (const PointTarget& target) {
    auto& p = m_point;
    if (!p.view || !target.item ||
        !(std::holds_alternative<HungBed> (*target.item) ||
          std::holds_alternative<Campfire> (*target.item)))
      return false;
    auto around = surroundings ();
    if (std::holds_alternative<Campfire> (*target.item))
      around.hearth_aim = target.at;
    auto& s = session ();
    for (const auto& a : affordances (s, surface (), &around)) {
      if (!pointing_detail::camp_offer (*target.item, target.at, a, s, around))
        continue;
      if (a.verb == Affordance::Verb::light_fire) {
        perform (s, surface (), &around, a);
        return true;
      }
      if (!a.refused) {
        const auto& v = *p.view;
        p.from_dial =
          FrameCameraReading { v.position, v.forward, v.view, v.field_of_view };
        use_dial_eye ();
        perform (s, surface (), &around, a);
        p.mode = Doing::on_foot ();
        p.focusing = {};
        p.shoulder = {};
      }
      return true;
    }
    return false;
  }

  // A different overlay can take the wheel without changing the route.
  void MoppeGame::dismiss_wheel () {
    m_interaction.withdraw ();
    m_heads_up.wheel.close ();
  }

  bool MoppeGame::keep_sheet (Interaction::Observation fact) {
    auto& wheel = m_heads_up.wheel;
    const auto status = m_interaction.observe (wheel.sheet (), fact);
    if (status == Interaction::Status::withdrawn) {
      // The gesture that interrupted reading still belongs to the rider.
      wheel.close ();
      m_point.cancel_route ();
      sync_pointer_capture ();
    }
    return status == Interaction::Status::open;
  }

  void MoppeGame::finish_interaction (bool accept, bool depart) {
    auto& wheel = m_heads_up.wheel;
    auto& p = m_point;
    const bool pad = wheel.controller ();
    const auto trees = m_interaction.trees ();
    const Interaction::Presence sighting { interaction_present () };
    if (trees) {
      const auto status = m_interaction.observe (trees, sighting);
      if (status == Interaction::Status::stale)
        return;
      if (status == Interaction::Status::open) {
        if (!accept)
          m_interaction.withdraw ();
        else {
          if (!p.view)
            return;
          const auto index = pointing_detail::pointed_partner (
            { *p.view, *m_renderer }, p.x, p.y, *trees);
          if (!m_interaction.tie (trees, index))
            return;
        }
      }
    } else {
      if (!keep_sheet (sighting))
        return;
      // A root dial has no Back wedge. Never let Escape choose its last
      // action (for example, towing the vehicle).
      const int last = wheel.count () - 1;
      if (!accept && !depart && wheel.action (last).kind != WheelAction::back)
        m_interaction.withdraw ();
      else if (depart ? !m_interaction.depart (wheel.sheet (), wheel.index ())
                      : !m_interaction.answer (wheel.sheet (),
                                               accept ? wheel.index () : last))
        return;
    }
    if (const auto sheet = m_interaction.current ()) {
      wheel.offer (sheet, pad);
      return;
    }
    wheel.close ();
    m_live_input.clear ();
    if (m_interaction.trees ()) {
      p.mode = logic ().m_doing;
      sync_pointer_capture ();
      return;
    }
    const auto choice = m_interaction.outcome ().value_or (Decision {});
    switch (choice.kind) {
    case Decision::return_to_pack:
      return open_customizer (false, CustomizerScreen::Tab::Letters);
    case Decision::pick_fruit:
      if (choice.harvest)
        pick_fruit (*choice.harvest);
      return open_pack (pad, { .plan = true });
    case Decision::sell:
      sell_one (choice.goods);
      return open_pack (pad, { .plan = true });
    case Decision::haul:
      if (p.target && p.target->item)
        if (const auto* machine = std::get_if<Machine> (&*p.target->item)) {
          if (!session ().hauling () && !take_rope (session (), *machine)) {
            p.target->haul = true;
            point_route ();
          }
        }
      break;
    case Decision::sauna:
      if (p.target && p.target->item &&
          std::holds_alternative<SaunaOffer> (*p.target->item))
        if (choose_sauna (choice.intent)) {
          p.last_x = p.x;
          p.last_y = p.y;
        }
      break;
    case Decision::fixture:
      // Continue as a click on that use alone: act here or walk over.
      if (p.target && p.target->item &&
          std::holds_alternative<FixtureChoice> (*p.target->item)) {
        const auto around = surroundings ();
        p.target = PointTarget { .at = p.target->at, .fixture = choice.act };
        if (affordances (session (), surface (), &around).matching (choice.act))
          take_offer (choice.act);
        else
          point_route ();
      }
      break;
    case Decision::fill:
      if (p.target && p.target->item)
        if (const auto* spot = std::get_if<FishingSpot> (&*p.target->item);
            spot && spot->fill) {
          p.target = PointTarget { spot->fill->water, *spot->fill };
          if (target_present (*p.target))
            point_route ();
        }
      break;
    case Decision::walk:
    case Decision::use:
      if (p.target) {
        if (choice.route) {
          walk_to (*choice.route);
          break;
        }
        if (choice.kind == Decision::use && begin_camp_view (*p.target))
          break;
        if (choice.kind == Decision::walk && p.target->item) {
          p.fast = false;
          if (const auto bank =
                pointing_detail::stand_at_bank (*p.target->item))
            p.target->at = *bank;
          p.target->item.reset ();
        }
        point_route ();
      }
      break;
    case Decision::ride:
    case Decision::pin:
      if (p.cruise && choice.kind == Decision::ride) {
        const auto* story = environment ("MOPPE_STORY");
        if (story && std::string_view (story) == "postcard")
          m_letters.carry (Letter::postcard, Reading::reel, logic ());
      }
      if (choice.kind == Decision::ride) {
        ride_to (choice.route);
        break;
      }
      m_heads_up.map.set_route (choice.route);
      update_destination (true);
      m_letters.address (choice.route);
      p.hovering = false;
      p.target.reset ();
      m_heads_up.map.show_route (plan (session ().subject_position ()));
      m_heads_up.map_pointer.reset ();
      m_heads_up.map_dragging = false;
      break;
    case Decision::scan:
      start_scan (duration_t {});
      break;
    case Decision::equipment:
      if (const auto gear = winter_gear (session (), world_ground ()))
        wheel.equipment (*gear, pad);
      break;
    case Decision::camp:
      take_offer (choice.act);
      break;
    case Decision::hang:
      p.target =
        PointTarget { hammock_middle (choice.hammock), choice.hammock };
      point_route ();
      break;
    case Decision::carry:
      m_letters.carry (
        choice.letter, choice.reading, logic (), m_heads_up.map.route ());
      break;
    case Decision::file:
      m_letters.put_back ();
      break;
    case Decision::cancel:
      break;
    }
    sync_pointer_capture ();
  }

  void MoppeGame::take_offer (const Affordance& offered) {
    // Use the choice the player saw, including the phase of a bite or
    // of supper. Do not send an E key to a world that has moved on.
    const auto around = surroundings ();
    const auto action =
      affordances (session (), surface (), &around).matching (offered);
    if (!action)
      return;
    if (action->verb == Affordance::Verb::step_out &&
        machine_kind (action->machine).medium == Medium::land) {
      const auto nearby = traffic (true);
      if (!step_out_safely (
            session (), action->machine, world_ground (), nearby.all ())) {
        m_point.mode = logic ().m_doing;
        m_point.braking = true;
        m_point.exit_blocked_until = m_point.age + 2.4f * u::s;
      }
    } else
      perform (session (), surface (), &around, *action);
    if (logic ().m_sand.active)
      focus_sand (true);
  }

  std::optional<Hud::PromptHit> MoppeGame::pointed_prompt () const {
    if (logic ().m_doing != Doing::on_foot ())
      return {};
    return m_heads_up.prompt_hit (std::pair { m_point.x, m_point.y });
  }

  // Holding the primary button starts a spray. Aim at the surface
  // under the pointer, including raised soil. The stream still has its
  // own flight time, gravity, range and collisions with solid objects.
  void MoppeGame::nozzle_pointer (seconds_t dt) {
    auto& p = m_point;
    auto& play = logic ().m_riga;
    const auto& plot = m_places.riga.kalna;
    if (!play.water.armed () || play.water.gesture || !plot ||
        overlay_open () || logic ().m_doing != Doing::on_foot ()) {
      p.nozzle_down = false;
      play.nozzle = {};
      return;
    }
    p.nozzle_time += dt;
    if (pointing () && p.nozzle_time < .165f * u::s &&
        hypot (p.x - p.tap_x, p.y - p.tap_y) < 6.f * u::pt)
      return;
    if (!play.nozzle.spray) {
      p.cancel_route ();
      p.target.reset ();
    }
    play.nozzle.spray = true;
    play.nozzle.aim.reset ();
    if (!pointing () || !p.view || !m_renderer || pointed_prompt ())
      return;
    const pointing_detail::Lens lens (*p.view, *m_renderer);
    const auto eye = lens.camera.position;
    const auto ray = lens.ray (p.x, p.y);
    const auto floor = world_ground ();
    const auto period = floor.period ();
    const auto at = [&] (meters_t d) {
      return pointing_detail::offset (eye, along (ray, d));
    };
    const auto below = [&] (meters_t d) {
      const auto q = at (d);
      return y_of (q) <=
             irrigation_play::soil (*plot, plan (q), period, floor.surface ());
    };
    const auto distance = (session ().walker ().position () - eye).magnitude ();
    auto lo = std::max (meters_t {}, distance - 15.f * u::m);
    const auto end = distance + 16.f * u::m;
    for (; lo < end; lo += .14f * u::m) {
      auto hi = lo + .14f * u::m;
      if (!below (hi))
        continue;
      for (int i = 0; i < 7; ++i) {
        const auto mid = (lo + hi) * .5f;
        (below (mid) ? hi : lo) = mid;
      }
      play.nozzle.aim = at (hi);
      return;
    }
    play.nozzle.aim = at (end);
  }

  std::vector<PointPlay::Landing>
  MoppeGame::survey_stops (const PostedRoute& route, Machine machine) const {
    std::vector<PointPlay::Landing> stops;
    if (route.club_trail || route.water)
      return {};
    const auto ground = world_ground ();
    const auto& places = generated_world ().route_graph ().places;
    constexpr auto bookend = 100.f * u::m;
    constexpr auto gap = 600.f * u::m;
    std::vector<PostedRoute::Turnoff> near;
    for (std::size_t i = 0; i < places.size (); ++i) {
      const auto& place = places[i];
      if (place.kind == terrain::PlaceKind::Waypoint ||
          place.abandoned > age_t {})
        continue;
      auto pin = place.at;
      if (place.kind == terrain::PlaceKind::ViewBench ||
          place.kind == terrain::PlaceKind::Campsite) {
        const auto& props = m_places.convivial.props;
        const auto prop = std::ranges::find (
          props, std::optional { i }, &ConvivialProp::route_place);
        if (prop == props.end ())
          continue;
        pin = plan (prop->at);
      }
      const auto stop = route.turnoff (i, pin, ground.period ());
      if (stop && stop->station > bookend &&
          stop->station < route.distance - bookend)
        near.push_back (*stop);
    }
    std::ranges::sort (near, {}, &PostedRoute::Turnoff::station);
    for (const auto& stop : near) {
      if (!stops.empty () && stop.station - stops.back ().turnoff.station < gap)
        continue;
      if (auto park = verge_at (route, stop, machine))
        stops.push_back ({ stop, *park });
    }
    return stops;
  }

  std::optional<plan_position_t>
  MoppeGame::verge_at (const PostedRoute& route,
                       const PostedRoute::Turnoff& stop,
                       Machine machine) const {
    const auto ground = world_ground ();
    const auto size = logic ().m_customization.avatar.vehicle_scale (machine);
    const auto radius = scaled_by (RideStop::clearance (machine), size);
    const auto& points = route.line.points;
    const auto way =
      direction_of (points[stop.section + 1] - points[stop.section]);
    const auto side = plan_unit_direction (
      Vec2 (-plan_value (way).z (), plan_value (way).x ()));
    const auto road = generated_world ().road_surface ().nearest (stop.at);
    if (road.bridge || !RoadRide::selectable (road))
      return {};
    // Some names sit on the centreline. Leave a vehicle's width on
    // the verge, towards the place when it has a definite side.
    const auto verge = road.half_width + road.shoulder + radius + 1.f * u::m;
    const auto across = stop.right < -1.f * u::m ? -verge : verge;
    RideBarriers walls;
    walls.gather (
      generated_world ().road_surface (), ground.period (), stop.at);
    // The bench itself can block a perpendicular crossing. Look for
    // a clear diagonal onto the verge either side of the furniture.
    const auto from = stop.at - along (way, pointing_detail::peel_off);
    for (auto shift : { -4.f, 0.f, 4.f, -7.f, 7.f }) {
      const auto park =
        stop.at + along (side, across) + along (way, shift * u::m);
      if (walls.clear (from, park, radius) &&
          !RoadRide::selectable (
            generated_world ().road_surface ().nearest (park)) &&
          ground.open (park, radius + .6f * u::m, 1.2f * u::m) &&
          pointing_detail::clear (ground,
                                  ground.on_ground (from),
                                  ground.on_ground (park),
                                  radius,
                                  riding_grade (machine),
                                  size)) {
        return park;
      }
    }
    return {};
  }

  void MoppeGame::prepare_finish (const PostedRoute& route, Machine machine) {
    auto& finish = m_point.finish;
    finish.reset ();
    if (route.name.empty () || route.finishes_on_foot () || route.club_trail)
      return;
    const auto ground = world_ground ();
    using Kind = terrain::PlaceKind;
    auto kind = Kind::Waypoint;
    const auto matches = [&] (const auto& place) {
      return length (terrain::torus_offset (
               place.at, route.place, ground.period ())) < 1.f * u::m;
    };
    const auto& places = ground.generated.route_graph ().places;
    const auto& roads = ground.generated.roads ().places;
    if (auto it = std::ranges::find_if (places, matches); it != places.end ())
      kind = it->kind;
    else if (auto road = std::ranges::find_if (roads, matches);
             road != roads.end ()) {
      using Road = terrain::RoadPlace::Kind;
      switch (road->kind) {
      case Road::Trailhead:
        kind = Kind::Trailhead;
        break;
      case Road::Landing:
        kind = Kind::Harbor;
        break;
      case Road::LakeOutlet:
        kind = Kind::LakeOutlet;
        break;
      case Road::Sanctuary:
        kind = Kind::Sanctuary;
        break;
      }
    } else
      return; // A personal pin promises the exact point, not a verge.
    // A village begins at its outskirts. A bench should be in sight.
    const auto reach = [kind] {
      switch (kind) {
      case Kind::Village:
        return 62.f * u::m;
      case Kind::Harbor:
      case Kind::Beach:
      case Kind::LakeOutlet:
        return 48.f * u::m;
      case Kind::Pass:
      case Kind::Summit:
      case Kind::Meadow:
      case Kind::Waterfall:
        return 40.f * u::m;
      case Kind::Trailhead:
      case Kind::Crossroads:
      case Kind::Sanctuary:
      case Kind::Garden:
        return 32.f * u::m;
      case Kind::Campsite:
      case Kind::Fountain:
      case Kind::ViewBench:
        return 22.f * u::m;
      case Kind::Waypoint:
      case Kind::Count:
        return 16.f * u::m;
      }
    }();
    const auto end = route.line.points.back ();
    const PostedRoute::Turnoff stop {
      0, route.sections.size () - 1, end, route.sections.back ().end, {}
    };
    auto park = verge_at (route, stop, machine);
    finish = PointPlay::Finish { kind,
                                 route.name,
                                 stop.station,
                                 reach,
                                 ground.on_ground (park.value_or (end)) };
  }

  Invitation PointPlay::invitation (const PlayDirector& director,
                                    const RideReadout& read) const {
    constexpr auto approach = 64.f * u::m;
    constexpr auto notice = 100.f * u::m;
    if (landing || !read.forward)
      return Invitation::none;
    const auto& fork = read.fork;
    PromptWindow window {
      .junction = fork && fork->exit &&
                  read.offer (fork->at, fork->distance, approach).has_value (),
      .arrival = finish && (finish->crossed || read.offer (plan (finish->mark),
                                                           finish->station,
                                                           finish->reach,
                                                           1.f * u::m))
    };
    if (!stops.empty ()) {
      const auto& stop = stops.front ().turnoff;
      window.stop = read.offer (stop.at, stop.station, notice).has_value ();
      window.beyond_fork = fork && stop.station > fork->distance;
    }
    return director.invite (window);
  }

  void PointPlay::accept_stop () {
    landing = stops.front ();
    stops.erase (stops.begin ());
  }

  std::optional<plan_position_t> PointPlay::approach_stop (meters_t& range) {
    if (!landing && stops.empty ())
      return {};
    const auto station = road->readout ()->station;
    while (!stops.empty () && stops.front ().turnoff.station <= station)
      stops.erase (stops.begin ());
    if (!landing)
      return {};
    using pointing_detail::peel_off;
    const auto distance = landing->turnoff.station - station;
    if (distance <= peel_off)
      return landing->park;
    range = std::min (range, distance - .7f * peel_off);
    return {};
  }

  void PointPlay::pause_trip () {
    paused = std::exchange (road, {});
    lead.reset ();
    landing.reset ();
    choices.clear ();
  }

  void PointPlay::rejoin () {
    road = std::exchange (paused, {});
    road->joined = false;
    road->beside = true;
    choices.clear ();
    braking = false;
    steering = {};
  }

  // The last few metres belong to the same obstacle search, traffic
  // checks and parking manoeuvres as a click on a patch of ground.
  void MoppeGame::park_at_landing (plan_position_t park) {
    auto& p = m_point;
    const auto ground = world_ground ();
    const auto here = plan (session ().subject_position ());
    p.pause_trip ();
    p.target = PointTarget { ground.on_ground (terrain::nearest_image (
                               park, here, ground.period ())),
                             {} };
    point_route ();
  }

  void MoppeGame::resume_trip () {
    m_point.rejoin ();
    point_route ();
  }

  void MoppeGame::answer_choice (PointPlay::Choice choice) {
    auto& p = m_point;
    p.choices.clear ();
    if (p.paused && p.braking && choice.planned && !choice.exit) {
      resume_trip ();
      return;
    }
    if (!p.road || !p.road->joined)
      return;
    const auto read = p.road->readout ();
    if (!read)
      return;
    const auto ask = p.invitation (m_director, *read);
    if (ask == Invitation::stop && !choice.exit && !choice.planned &&
        choice.station == p.stops.front ().turnoff.station) {
      p.accept_stop ();
      return;
    }
    if (ask != Invitation::junction || !choice.exit || choice.planned ||
        choice.station != read->fork->distance)
      return;
    const auto& world = generated_world ();
    const auto& roads = world.roads ();
    plan_position_t destination {};
    std::string name;
    if (choice.exit->place) {
      const auto i = *choice.exit->place;
      destination =
        i < roads.places.size ()
          ? roads.places[i].at
          : world.route_graph ().places[i - roads.places.size ()].at;
      name = m_sign_names[i];
    }
    const auto route = take_exit (m_signs.graph (),
                                  roads,
                                  world_ground ().period (),
                                  *p.road->route,
                                  *read->fork,
                                  *choice.exit,
                                  destination,
                                  std::move (name));
    if (!route)
      return;
    p.road->route = route;
    p.stops = survey_stops (*route, p.mode.machine);
    prepare_finish (*route, p.mode.machine);
    m_heads_up.map.set_route (route);
    m_letters.address (route);
    update_destination ();
  }

  void MoppeGame::point_click () {
    if (logic ().m_riga.yard.sliding)
      return;
    auto& p = m_point;
    if (p.mode == logic ().m_doing &&
        p.pull.resume ({ p.age, p.x, p.y }, platform::touch_controls ())) {
      pull_target (false);
      return;
    }
    for (const auto& choice : p.choices)
      if (choice.contains (p.x, p.y)) {
        answer_choice (choice);
        return;
      }
    if (m_interaction.trees ()) {
      finish_interaction (true);
      return;
    }
    if (const auto prompt = pointed_prompt ()) {
      if (prompt->basket)
        open_pack (false, { .basket = true });
      else if (prompt->cable)
        logic ().m_cable.pressed = true;
      else if (prompt->sauna_use)
        sauna_key (platform::Key::E, false);
      else if (prompt->action) {
        p.cancel_route ();
        take_offer (*prompt->action);
      }
      return;
    }
    auto hit = point_target ();
    logic ().m_sauna.intent = SaunaIntent::none;
    if (p.paused && p.braking && hit && hit->ride == RideTap::go &&
        !hit->item &&
        RoadRide::selectable (
          generated_world ().road_surface ().nearest (plan (hit->at)))) {
      resume_trip ();
      return;
    }
    if (hit && hit->ride != RideTap::go) {
      if (hit->ride == RideTap::stop) {
        stop_ride ();
      } else {
        const auto machine = logic ().m_doing.machine;
        p.cancel_route ();
        take_offer ({ .verb = Affordance::Verb::step_out,
                      .button = Button::mount,
                      .prompted = false,
                      .machine = machine });
      }
      return;
    }
    // Only the hiker runs on a double tap. A rider can redirect the
    // trip without changing the pace.
    const PointTap last { p.last_click, p.last_x, p.last_y };
    const auto foot = logic ().m_doing == Doing::on_foot ();
    if (!foot &&
        machine_kind (logic ().m_doing.machine).medium == Medium::water) {
      // A hold uses local soundings. Only a tap or release needs a
      // surveyed voyage, which can search the entire lake.
      p.cancel_route ();
      p.mode = logic ().m_doing;
      p.target = hit;
      p.pull.press (p.x, p.y);
      return;
    }
    const bool moving = p.en_route (logic ().m_doing);
    if (foot && moving && p.target && !p.target->item &&
        last.repeated ({ p.age, p.x, p.y }, platform::touch_controls ())) {
      p.fast = true;
      p.pull.press (p.x, p.y);
      p.last_click = p.age;
      return;
    }
    // An action replaces the destination, not the pace. Sample it before
    // the dial stops the route, never from a trip that already ended.
    p.fast = foot && moving && p.fast && hit && (hit->item || hit->fixture);
    // Even a sweep starting above the horizon is a new gesture. Don't
    // keep driving or complete the previous action while it finds land.
    const auto turn = p.steering.turn;
    p.cancel_route ();
    p.target.reset ();
    p.last_click = -1.f * u::s;
    if (!hit) {
      // The gesture can still sweep down from the horizon.
      if (!logic ().m_camp.resting) {
        p.mode = logic ().m_doing;
        p.pull.press (p.x, p.y);
      }
      return;
    }
    if (hit->in_hand) {
      if (!hit->in_hand->refused)
        take_offer (*hit->in_hand);
      return;
    }
    if (hit->fixture) {
      if (hit->fixture->refused)
        return;
      const auto around = surroundings ();
      const auto near =
        hit->fixture->activity != RigaAction::irrigate ||
        pointing_detail::gap (hit->at, session ().walker ().position ()) <
          .34f * u::m;
      if (near && affordances (session (), surface (), &around)
                    .matching (*hit->fixture)) {
        take_offer (*hit->fixture);
        return;
      }
    }
    if (hit->item) {
      if (auto* sign = std::get_if<Signpost> (&*hit->item)) {
        const auto posts = m_signs.posts ();
        if (sign->post >= posts.size ())
          return;
        sign->guide = read_post (posts[sign->post],
                                 generated_world ().roads (),
                                 m_sign_names,
                                 world_ground ().period (),
                                 !foot,
                                 &m_signs.graph (),
                                 plan (session ().subject_position ()));
        if (sign->guide->ways.empty ())
          return;
        p.mode = logic ().m_doing;
        p.braking = !foot;
      }
    }
    p.target = hit;
    if (hit->item) {
      if (std::holds_alternative<Backpack> (*hit->item)) {
        open_pack (false);
        return;
      }
      m_live_input.clear ();
      p.subject = anchor_of (hit->at, *hit->item);
      p.shoulder = {};
      if (std::holds_alternative<Campfire> (*hit->item) ||
          std::holds_alternative<HungBed> (*hit->item)) {
        const auto ground = world_ground ();
        const auto clear = [&] (position_t from, position_t to) {
          const auto chord = to - from;
          if (ground.trunks.cast_mover (from, {}, {}, .18f * u::m, chord) <
              1.f * proportion[one])
            return false;
          for (int i = 1; i <= 16; ++i) {
            const auto eye = pointing_detail::offset (from, chord * (i / 16.f));
            if (y_of (ground.on_ground (plan (eye))) + .18f * u::m > y_of (eye))
              return false;
          }
          return true;
        };
        p.shoulder = see_past_walker (
          p.view->position, p.subject, session ().walker ().position (), clear);
      }
      const auto range = length (position_value (p.subject) -
                                 position_value (p.view->position)) *
                         u::m;
      const auto small = std::holds_alternative<Specimen> (*hit->item);
      p.magnification = std::clamp (scalar_value (range / (4.4f * u::m)),
                                    small ? 2.52f : 1.65f,
                                    small ? 3.25f : 2.4f) *
                        scale_factor[one];
      m_interaction.show (*hit->item);
      m_heads_up.wheel.offer (m_interaction.current ());
      // In an architectural cutaway the camera holds the room, so the
      // fixture stays where the user tapped. Elsewhere it reframes.
      if (std::holds_alternative<SaunaOffer> (*hit->item)) {
        const auto safe = platform::safe_insets ();
        const pointing_detail::Lens lens (*p.view, *m_renderer);
        const auto body = pointing_detail::offset (
          session ().walker ().position (),
          displacement (0.f * u::m, 1.12f * u::m, 0.f * u::m));
        auto actor = lens.project (terrain::nearest_image (
          body, lens.camera.position, places_period ()));
        if (actor) {
          actor->first -= safe.left;
          actor->second -= safe.top;
        }
        m_heads_up.wheel.beside (p.x - safe.left, p.y - safe.top, actor);
      }
      return;
    }
    p.last_click = p.age;
    p.last_x = p.x;
    p.last_y = p.y;
    p.pull.press (p.x, p.y);
    if (!foot) {
      // Redirect from the current lock instead of snapping straight.
      if (moving)
        p.steering.turn = turn;
      p.mode = logic ().m_doing;
      const auto& world = generated_world ();
      const auto ground = world_ground ();
      const auto here = plan (session ().subject_position ());
      p.road = RoadRide::choose (world.roads (),
                                 world.road_surface (),
                                 ground.period (),
                                 here,
                                 session ().subject_heading (),
                                 plan (hit->at));
    }
    point_route ();
  }

  void MoppeGame::walk_to (const PostedRoute& path) {
    const auto world = world_ground ();
    const auto entry =
      path.join_trail (plan (session ().subject_position ()), world.period ());
    if (!entry || logic ().m_doing != Doing::on_foot ())
      return;
    auto& p = m_point;
    p.cancel_route ();
    p.enabled = m_pointer_free = true;
    p.fast = p.hovering = p.orbiting = p.released = false;
    p.last_click = -1.f * u::s;
    logic ().m_cam_mode = CAM_CHASE;
    m_live_input.clear ();
    const auto& line = path.line.points;
    for (std::size_t i = line.size (); i-- > entry->next;)
      if (length (line[i] + entry->shift - entry->ahead) > .4f * u::m)
        p.bends.push_back (world.on_ground (line[i] + entry->shift));
    p.target = PointTarget { world.on_ground (entry->ahead), {} };
    p.look_ahead = true;
    point_route ();
  }

  void MoppeGame::point_route (bool guiding) {
    auto& p = m_point;
    p.mode = logic ().m_doing;
    p.route_blocked_until = {};
    const bool foot = p.mode == Doing::on_foot ();
    const pointing_detail::Travel travel (p.mode,
                                          logic ().m_customization.avatar);
    const auto radius = travel.radius;
    const auto& action = p.target->item;
    const auto* fire = action ? std::get_if<Campfire> (&*action) : nullptr;
    const auto reach =
      !action ? std::min (.24f * u::m, scaled_by (.24f * u::m, travel.size))
      : fire && fire->kind != Campfire::open      ? 1.6f * u::m
      : std::holds_alternative<Machine> (*action) ? 1.5f * u::m
                                                  : .65f * u::m;
    MOPPE_PROFILE_ZONE ("point.route");
    const auto ground = world_ground ();
    p.onward = false;
    p.doorway = false;
    std::optional<position_t> approach;
    if (foot && !action) {
      auto leg = riga_passage (m_places.riga,
                               ground.period (),
                               session ().walker ().position (),
                               p.target->at);
      if (!leg.path.empty ()) {
        p.search.cancel ();
        p.path = std::move (leg.path);
        p.onward = p.doorway = leg.leaving;
        p.progress = {};
        p.braking = false;
        return;
      }
      approach = leg.approach;
    }
    if (foot && logic ().m_sauna.under_roof && !action) {
      // The ray has already resolved the accessible floor. Sending a
      // loft click through the terrain planner would drop it 2.46 m.
      p.search.cancel ();
      p.path.assign (1, p.target->at);
      p.progress = {};
      p.braking = false;
      return;
    }
    const auto start = ground.on_ground (plan (session ().subject_position ()));
    if (!foot) {
      const auto& world = ground.generated;
      const auto here = plan (start);
      p.walls.gather (world.road_surface (), ground.period (), here);
      if (p.road) {
        p.lead = p.road->follow (world.roads (),
                                 ground.period (),
                                 here,
                                 session ().subject_speed_kmh (),
                                 p.pace,
                                 p.walls);
        if (p.lead)
          return;
        const auto entry = p.road->approach (
          world.roads (), ground.period (), here, p.walls, radius);
        p.target->at = ground.on_ground (entry);
      }
    }
    const auto bank =
      action ? pointing_detail::stand_at_bank (*action) : std::nullopt;
    const auto end =
      bank ? *bank : ground.on_ground (plan (approach.value_or (p.target->at)));
    p.search.cancel ();
    p.braking = false;
    const auto delta = plan (end) - plan (start);
    const auto distance = length (delta);
    p.onward = distance > LocalRoute::range_steps * travel.spacing;
    const auto leg = LocalRoute::leg_steps * travel.spacing;
    const auto next =
      p.onward
        ? ground.on_ground (plan (start) + along (direction_of (delta), leg))
        : end;
    if (approach && !p.onward)
      p.onward = p.doorway = true;
    const auto limit = pointing_detail::route_grade (p.mode);
    const auto clear = [&] (position_t a, position_t b) {
      return (foot || p.walls.clear (plan (a), plan (b), radius)) &&
             pointing_detail::clear (ground, a, b, radius, limit, travel.size);
    };
    p.progress = {};
    // A pin on a road running past the side of the fire station is
    // often behind the parked tender. Clear the bay in a straight line
    // before steering round, leaving the full wheelbase and turning arc
    // outside. Use the same sweeps as a cross-country approach.
    const auto& bay = m_places.base.garage;
    if (p.road && p.mode == Doing::driving (Machine::fire_truck) && bay.valid &&
        m_manual_garage_door.value_or (true) &&
        pointing_detail::gap (start, bay.bay_spot) < garage_half_depth &&
        dot (direction_value (session ().subject_heading ()),
             direction_value (bay.forward)) > .93f) {
      const auto out =
        plan_unit_direction (plan (direction_value (bay.forward)));
      const auto apron = ground.on_ground (
        plan (bay.at) + along (out, garage_half_depth + 15.f * u::m));
      if (clear (start, apron) && clear (apron, next)) {
        p.path = { next, apron };
        return;
      }
    }
    const bool straight = distance <= reach || clear (start, next);
    // A hand asks to pass the rock, not to return to a point inside
    // it. Try the smallest clear departure, favouring the same side
    // frame to frame. A release still routes to the exact pin.
    if (guiding && !straight && !foot && !p.road) {
      const auto d = plan_value (direction_of (delta));
      auto side = Vec2 (-d.z (), d.x ());
      if (!p.path.empty () &&
          dot (side, plan_value (plan (p.path.back ()) - plan (start))) < 0.f)
        side = -side;
      for (int i : { 1, -1, 2, -2, 3, -3, 4, -4 }) {
        const auto way =
          plan_unit_direction (normalized (d + side * (.12f * i)));
        const auto to = ground.on_ground (
          plan (start) + along (way, p.onward ? leg : distance));
        if (clear (start, to)) {
          p.path.assign (1, to);
          return;
        }
      }
    }
    if ((!straight || !p.pull.dragging) && !action && !p.road &&
        !p.look_ahead && p.bends.empty () &&
        (foot || p.mode.machine == Machine::bike || p.pull.dragging)) {
      // Rank against the height field. Only contenders need the full
      // collision surface, including decks, floors and ice.
      auto line = LocalRoute::terrain_line (
        start,
        next,
        [&] (plan_position_t q) {
          return terrain::at_elevation (q, ground.elevation (q));
        },
        ground.generated.road_surface (),
        [&] (position_t a, position_t b) {
          return clear (ground.on_ground (plan (a)),
                        ground.on_ground (plan (b)));
        },
        p.path,
        p.pull.dragging && !straight);
      if (!line.empty ()) {
        for (auto& bend : line)
          bend = ground.on_ground (plan (bend));
        p.path = std::move (line);
        return;
      }
    }
    if (straight) {
      p.path.assign (1, next);
    } else
      travel.detour (p, start, end, next, reach, guiding);
  }

  void MoppeGame::advance_route () {
    MOPPE_PROFILE_ZONE ("point.detour");
    auto& p = m_point;
    const auto ground = world_ground ();
    const auto limit = pointing_detail::route_grade (p.mode);
    const pointing_detail::Travel travel (p.mode,
                                          logic ().m_customization.avatar);
    auto result = p.search.advance (
      [&] (plan_position_t q) { return ground.on_ground (q); },
      [&] (position_t a, position_t b, meters_t radius) {
        return (p.mode == Doing::on_foot () ||
                p.walls.clear (plan (a), plan (b), radius)) &&
               pointing_detail::clear (
                 ground, a, b, radius, limit, travel.size);
      });
    if (!result)
      return;
    p.path = std::move (*result);
    if (p.path.empty ()) {
      p.road.reset ();
      p.route_blocked_until = p.age + 2.4f * u::s;
      p.braking = p.mode != Doing::on_foot () && !p.pull.dragging;
    }
    p.progress = {};
  }

  void MoppeGame::follow_point (InputFrame& input,
                                seconds_t dt,
                                const Surroundings& around,
                                std::span<const MachineBody> traffic) {
    using namespace pointing_detail;
    auto& p = m_point;
    p.age += dt;
    static const bool range_film = environment ("MOPPE_RANGE_FILM");
    if (range_film) {
      using platform::Key;
      auto& g = m_heads_up.gallery;
      if (!g.active) {
        key (Key::Shift, true);
        key (Key::Tab, true);
        key (Key::Tab, false);
        key (Key::Shift, false);
        key (Key::G, true);
        key (Key::G, false);
      } else if (g.near && g.bells.count < 5) {
        // Follow the real sights, including the bob of the helmet camera.
        constexpr int order[] = { 4, 2, 1, 3, 0 };
        const int n = g.bells.count;
        const auto d = displacement_value (g.visible[order[n]] - g.eye);
        const auto depth = dot (d, direction_value (g.ahead));
        const auto until = (2.1f + n * .73f) * u::s - p.age;
        if (depth > .1f && until < .55f * u::s) {
          const auto ease =
            std::clamp (scalar_value (dt / std::max (dt, until)), 0.f, 1.f);
          const auto x = g.principal.x +
                         g.focal * (dot (d, direction_value (g.right)) / depth);
          const auto y =
            g.principal.y - g.focal * (dot (d, direction_value (g.up)) / depth);
          g.aim.x += (x - g.aim.x) * ease;
          g.aim.y += (y - g.aim.y) * ease;
          if (until <= seconds_t {}) {
            key (Key::Space, true);
            key (Key::Space, false);
          }
        }
      } else if (g.bells.count == 5 && p.age < 8.4f * u::s) {
        input.drive = .58f * control_signal[one];
      }
      return;
    }
    if (p.reel)
      point_reel (dt);
    if (p.cruise)
      cruise_reel (dt);
    const auto& wheel = m_heads_up.wheel;
    const bool foot = logic ().m_doing == Doing::on_foot ();
    const bool manual = SteeringState::manual_control (input, logic ().m_doing);
    // A rider taking over must also release the sign's brake this tick.
    if (wheel.sheet ())
      keep_sheet (Interaction::Controls { .riding = !foot, .manual = manual });
    const bool examining = wheel.sheet () && p.target.has_value ();
    const auto ease = p.shoulder.magnitude () > meters_t {} ? .68f : 1.f;
    p.focusing = std::clamp (p.focusing + ease * (examining ? dt : -1.32f * dt),
                             seconds_t {},
                             focus_time);
    if (p.reel && logic ().m_sauna.visit < seconds_t {} &&
        p.age > 19.f * u::s && p.age < 22.f * u::s)
      input.look_yaw = -.42f * u::rad / u::s * dt;
    auto& s = session ();
    const auto here = s.subject_position ();
    const auto heading = s.subject_heading ();
    const bool postcard =
      m_letters.filming () && m_letters.carried () == Letter::postcard;
    const auto guidance = m_director.guidance (
      { .manual = manual && !p.assisting,
        .mode_changed = p.mode != logic ().m_doing,
        .cycle_camera = input.cycle_camera,
        .hang_on_foot = foot && input.hang_hammock,
        .postcard = postcard,
        .guiding = p.assisting || play_plan ().guiding () });
    if (guidance == Guidance::cancel) {
      if (m_interaction.trees ())
        m_interaction.withdraw ();
      p.cancel_route ();
      if (!examining) {
        p.target.reset ();
        p.fast = false;
        p.last_click = -1.f * u::s;
      }
    } else if (const auto trees = m_interaction.trees ())
      m_interaction.observe (trees,
                             Interaction::Presence { interaction_present () });
    if (p.from_dial) {
      const auto& camp = logic ().m_camp;
      const auto now = logic ().m_total_time;
      // The new camera owns both eye and lens once settled. In
      // particular, its return journey should end in ordinary play.
      if (camp.resting ? hammock_load (camp, now) >= 1.f * proportion[one]
                       : !camp.pan.on ||
                           pan_focus (camp.pan, now) >= 1.f * proportion[one])
        p.from_dial.reset ();
    }
    const bool orbit = point_view ();
    if (orbit != s.orbit.has_value () || (p.released && can_point ()))
      p.released = p.orbiting = false;
    const auto vista = p.vistas.update (
      world_ground (),
      { .at = here,
        .heading = heading,
        .speed = s.subject_speed_kmh (),
        .zoom = p.zoom,
        .road = p.road ? &*p.road : nullptr,
        .lead = p.lead ? &*p.lead : nullptr,
        .enabled = orbit && !foot && pointing () && !postcard && !p.reel &&
                   !m_heads_up.map.expanded (),
        .manual = manual || p.orbiting || input.look_yaw != radians_t {} ||
                  input.look_pitch != radians_t {},
        .busy = examining || p.pull.held || p.search.pending () || p.stopping ||
                p.braking || p.waiting || p.focusing > seconds_t {},
        .turn = p.steering.turn },
      dt);
    s.orbit_lower = vista.lower;
    s.adventure.reset ();
    if (!orbit) {
      s.orbit.reset ();
    } else {
      // The play director selects the lens. Close-ups and the road
      // camera borrow this composition. Films supply their own.
      if (play_plan ().scene == PlayScene::point && !input.cycle_camera) {
        const auto guiding =
          foot && !p.pull.dragging && !p.path.empty () && !p.search.pending ();
        // A meal can still be frying long after the cook has looked up.
        const auto& camp = logic ().m_camp;
        const auto at_fire =
          foot && pan_focus (camp.pan, logic ().m_total_time) > proportion_t {};
        static const bool cinematic = environment ("MOPPE_CINEMATIC");
        const auto course = p.pull.dragging && p.pull.course ? *p.pull.course
                            : !foot && p.road && p.lead
                              ? along (p.lead->way, 12.f * u::m)
                              : plan_displacement_t {};
        if (p.age >= p.next_outlook) {
          const auto way =
            length (course) > 1.f * u::m
              ? unit_direction (lift (plan_value (direction_of (course))))
              : heading;
          p.landscape = outlook (world_ground (), here, way);
          p.next_outlook = p.age + .2f * u::s;
        }
        s.adventure = AdventureIntent {
          .destination =
            guiding ? std::optional { *p.destination () } : std::nullopt,
          .pan = p.pan,
          .zoom = p.zoom,
          .aspect = p.view ? p.view->aspect : 1.6f * aspect_ratio[one],
          .field_of_view = CHASE_FIELD_OF_VIEW,
          .looking =
            input.look_yaw != radians_t {} || input.look_pitch != radians_t {},
          .framing = p.orbiting && p.panning,
          .busy = examining || p.focusing > seconds_t {} ||
                  p.from_dial.has_value () || camp.resting || at_fire,
          .vista = abs (vista.yaw) > .01f * u::rad,
          .reveal = vista.reveal,
          .landscape = p.landscape,
          .course = course,
          .cinematic = cinematic
        };
      }
      s.orbit_zoom +=
        (p.zoom - s.orbit_zoom) *
        smoothing_alpha (11.f / u::s, dt).numerical_value_in (one);
      if (!s.orbit)
        s.orbit = heading;
      p.idle += dt;
      auto pan = input.look_yaw;
      input.look_yaw = {};
      constexpr auto hold = 1.8f * u::s;
      if (pan != radians_t {} || input.look_pitch != radians_t {} ||
          p.orbiting) {
        p.idle = {};
        p.look_ahead = false;
      } else if (foot && p.look_ahead && !p.path.empty () &&
                 p.focusing <= seconds_t {}) {
        // A post can send the walker behind the starting camera. Ease
        // toward the destination once, avoiding a swing at each bend.
        // Any manual look releases this framing for the rest of the walk.
        const auto end = *p.destination ();
        if (gap (here, end) > 6.f * u::m) {
          const auto aim =
            direction_of (at_height (plan (end), y_of (here)) - here);
          const auto limit = 1.18f * u::rad / u::s * dt;
          pan = std::clamp (
            -yaw_between (*s.orbit, aim) *
              smoothing_alpha (1.7f / u::s, dt).numerical_value_in (one),
            -limit,
            limit);
        }
      } else if (p.idle > hold && !foot &&
                 s.subject_speed_kmh () > 3.f * u::km / u::h &&
                 !(p.braking &&
                   p.mode == Doing::driving (Machine::fire_truck))) {
        auto aim = yaw_between (*s.orbit, heading) + vista.yaw;
        // A pump stop faces down the road, with the fire off to one side.
        // Leave the flames in view when the driver reaches the verge.
        if (p.mode == Doing::driving (Machine::fire_truck) && p.road &&
            p.road->route && p.lead && p.lead->end < 22.f * u::m) {
          const auto period = places_period ();
          const auto pin =
            terrain::nearest_image (p.road->route->place, plan (here), period);
          for (const auto& tree :
               session ().firefighting ().wildfire.trees ()) {
            const auto root =
              terrain::nearest_image (plan (tree.root), pin, period);
            if (tree.intensity > .02f * proportion[one] &&
                length (root - pin) < 15.f * u::m &&
                length (pin - plan (here)) > 2.f * u::m) {
              aim = yaw_between (
                *s.orbit, direction_of (at_height (pin, y_of (here)) - here));
              break;
            }
          }
        }
        pan = -aim * smoothing_alpha (1.6f / u::s, dt).numerical_value_in (one);
      }
      *s.orbit =
        unit_direction (normalized (yawed (direction_value (*s.orbit), -pan)));
      // A loaded wheelbarrow steers around its wheel. Keep the last
      // heading when the player releases A/D or pans the camera.
      if (manual && foot && !logic ().m_riga.yard.pushing)
        s.walker ().turn_by (-yaw_between (heading, *s.orbit));
    }
    p.pan = {};
    if (p.pending_grab || p.gripping) {
      follow_grip (input, dt);
      if (p.gripping)
        return;
    }
    p.pull.update (p.x, p.y, p.road.has_value (), dt);
    if (p.pull.dragging) {
      p.braking = false;
      pull_target (false, dt);
    }
    // Roll the window forward before either follower brakes for a pin.
    const Travel travel (p.mode, logic ().m_customization.avatar);
    const auto handoff =
      std::min (6.f * u::m, scaled_by (6.f * u::m, travel.size));
    if (!p.search.pending () && p.path.size () == 1) {
      const auto remaining = gap (here, p.path.back ());
      if (p.onward && remaining < (p.doorway ? .36f * u::m : handoff))
        point_route ();
      else if (foot && !p.onward && !p.bends.empty () &&
               remaining < scaled_by (.46f * u::m, travel.size)) {
        // Carry the stride through a bend. Sweep to the next one from
        // the hiker's actual position, including any new obstacles.
        p.path.clear ();
        p.target = PointTarget { p.bends.back (), {} };
        p.bends.pop_back ();
        point_route ();
      }
    }
    if (p.search.pending ())
      advance_route ();
    if (!foot && examining && p.mode == logic ().m_doing)
      p.braking = true;
    if (p.focusing > .24f * u::s && !p.braking)
      return;
    if (!foot) {
      if (p.stopping)
        slow_ride (input, dt, traffic);
      else if (p.pull.held || p.road || p.search.pending () || !p.path.empty ())
        steer_ride (input, dt, traffic, vista.reveal);
      if (p.braking || p.waiting) {
        // Below walking pace S selects reverse. Hold the machine's
        // actual brake instead, until a fresh gesture or manual input.
        input.following_path = true;
        if (p.mode.machine == Machine::bike || pedalled (p.mode))
          input.run = true;
        else
          input.boost = 1.f * proportion[one];
      }
      return;
    }
    if (p.path.empty ())
      return;
    const auto dist = gap (here, p.path.back ());
    if (p.progress.stalled (dist, dt)) {
      p.path.clear ();
      return;
    }
    const bool last = p.path.size () == 1 && !p.onward;
    // Let a walk to a small fitting finish close enough to turn its
    // handle. Other fixtures can be used from the edge of the path.
    const auto reach =
      p.target->fixture && p.target->fixture->activity == RigaAction::irrigate
        ? .34f * u::m
        : .76f * u::m;
    if (last && p.target->fixture && dist < reach) {
      // Re-read the same offer. For example, rain can start a crop
      // growing during the walk, or another visitor can take the bed.
      if (const auto current = affordances (s, surface (), &around)
                                 .matching (*p.target->fixture)) {
        perform (s, surface (), &around, *current);
        if (s.logic ().m_sand.active)
          focus_sand (true);
        p.path.clear ();
        return;
      }
    }
    const auto& action = p.target->item;
    const auto bank = last && action ? stand_at_bank (*action) : std::nullopt;
    const bool ready = bank && dist <= .32f * u::m;
    const auto goal =
      last && action && (!bank || ready) ? p.target->at : p.path.back ();
    const auto toward = goal - here;
    const auto angle = gap (goal, here) > .01f * u::m
                         ? -yaw_between (heading, direction_of (toward))
                         : radians_t {};
    s.walker ().turn_by (p.pull.face (angle, dt));
    if (ready) {
      // Walk to the bank, then turn in place and aim at the actual pick.
      // An aimed cast shares the ordinary water, hand and tackle checks.
      if (abs (angle) > .066f * u::rad)
        return;
      auto directed = around;
      const auto fill = std::holds_alternative<Scoop> (*action);
      using V = Affordance::Verb;
      (fill ? directed.scoop_aim : directed.cast_aim) = p.target->at;
      for (const auto& a : affordances (s, surface (), &directed))
        if (a.verb == (fill ? V::take_water : V::cast) && !a.refused) {
          perform (s, surface (), &directed, a);
          break;
        }
      p.path.clear ();
      return;
    }
    const auto* trees =
      last && action ? std::get_if<HammockSite> (&*action) : nullptr;
    if (last && action && !bank &&
        gap (goal, here) < (trees ? 1.15f : 5.f) * u::m) {
      if (!target_present (*p.target)) {
        p.path.clear ();
        return;
      }
      using V = Affordance::Verb;
      const auto* vehicle = std::get_if<Machine> (&*action);
      if (vehicle && p.target->haul && take_rope (s, *vehicle)) {
        p.path.clear ();
        return;
      }
      const auto* cap = std::get_if<Specimen> (&*action);
      const auto* box = std::get_if<NestBox> (&*action);
      const auto* meal = std::get_if<CookingPan> (&*action);
      auto directed = around;
      if (trees)
        directed.hammock_aim = *trees;
      if (std::holds_alternative<Campfire> (*action))
        directed.hearth_aim = p.target->at;
      for (const auto& a : affordances (s, surface (), &directed)) {
        if (meal && a.verb == V::cook) {
          // A toss that expired during the walk must never turn into
          // eating. Stop beside the pan and leave the new prompt live.
          if (a.same_offer (meal->action))
            perform (s, surface (), &directed, a);
          p.path.clear ();
          return;
        }
        if ((vehicle && !p.target->haul && a.verb == V::take &&
             a.machine == *vehicle) ||
            (cap && a.verb == V::pick && a.object == cap->site) ||
            (box && a.verb == V::take_egg && a.object == box->site) ||
            (a.verb == V::hang_hammock && trees) ||
            camp_offer (*action, p.target->at, a, s, directed)) {
          if (a.refused) {
            p.path.clear ();
            return;
          }
          perform (s, surface (), &directed, a);
          p.path.clear ();
          return;
        }
      }
    }
    const auto size = travel.size.numerical_value_in (one);
    const auto arrive =
      .27f * u::m *
      (action || p.target->fixture || p.doorway ? std::min (1.f, size) : size);
    if (dist <= arrive) {
      if (!last || !action) {
        p.path.pop_back ();
        p.progress = {};
        if (p.path.empty ())
          p.look_ahead = false;
      }
    } else {
      if (p.orbiting && p.panning)
        input.run = false;
      const auto reach = p.pull.dragging && p.pull.course
                           ? length (*p.pull.course)
                           : gap (here, p.path.front ());
      const auto keep_running =
        p.pull.running && !p.pull.dragging &&
        p.pull.continuing ({ p.age, p.x, p.y }, platform::touch_controls ());
      p.pull.walk (input, reach / size, angle, p.fast || keep_running);
      p.pull.running |= keep_running;
      // Braking distance grows with the square of running speed.
      if (size > 1.f && dist < 1.f * u::m * size)
        input.run = false;
    }
  }

  void MoppeGame::release_ride (points_t x, points_t y) {
    auto& p = m_point;
    if (!m_ready || !pointing () || p.mode != logic ().m_doing) {
      p.cancel_route ();
      return;
    }
    if (p.pull.locked)
      return;
    p.x = x;
    p.y = y;
    p.pull.update (x, y, p.road.has_value (), seconds_t {});
    // A drag leaves a finite destination even if a road happens to
    // cross the release point. Rejoining a road takes a deliberate tap.
    if (p.mode.way == Doing::Way::driving &&
        machine_kind (p.mode.machine).medium == Medium::water) {
      const auto hit = p.pull.dragging ? point_target () : p.target;
      auto pull = p.pull;
      p.path.clear ();
      if (hit) {
        const auto trip = plan_water (world_ground (),
                                      plan (session ().subject_position ()),
                                      plan (hit->at),
                                      {});
        if (!ride_to (trip.route))
          p.route_blocked_until = p.age + 2.f * u::s;
      }
      p.pull = pull;
    } else if (p.pull.dragging) {
      pull_target (true);
      p.last_click = -1.f * u::s;
    }
    p.pull.lift ({ p.age, x, y });
  }

  void MoppeGame::pull_target (bool final, seconds_t dt) {
    using namespace pointing_detail;
    auto& p = m_point;
    const auto origin = session ().subject_position ();
    auto hit = point_target (!final);
    const Travel travel (p.mode, logic ().m_customization.avatar);
    // Turn the bearing independently of reach. A sweep across the
    // horizon mustn't steer harder just because the ray got longer.
    if (!final && hit && !p.pull.locked) {
      auto delta = plan (hit->at) - plan (origin);
      const auto reach = length (delta);
      const auto dead_zone = scaled_by (.1f * u::m, travel.size);
      if (reach > dead_zone) {
        auto way = direction_of (delta);
        if (p.pull.course && length (*p.pull.course) > dead_zone) {
          const auto previous = direction_of (
            at_height (plan (origin) + *p.pull.course, y_of (origin)) - origin);
          const auto angle =
            yaw_between (previous, direction_of (hit->at - origin));
          const auto limit = 3.f * u::rad / u::s * dt;
          const auto step = std::clamp (
            angle * smoothing_alpha (6.f / u::s, dt).numerical_value_in (one),
            -limit,
            limit);
          way = plan_unit_direction (
            plan (yawed (direction_value (previous), step)));
        }
        // A hold only asks for the immediate approach. Don't dodge a
        // distant tree or commit to the far side of a winding road.
        // A boat needs a full coast to the bank in view: its helm
        // budgets 3.5 seconds of clear water at the requested speed.
        delta = along (way, std::min (reach, travel.horizon));
      }
      p.pull.course = delta;
    }
    if (!final && !p.pull.plan_due (p.search.pending ()))
      return;
    p.stopping.reset ();
    if (hit) {
      if (!final && p.pull.course)
        hit->at = at_height (plan (origin) + *p.pull.course, y_of (origin));
      if (p.mode.way == Doing::Way::driving &&
          machine_kind (p.mode.machine).medium == Medium::water) {
        p.road.reset ();
        p.lead.reset ();
        p.finish.reset ();
        p.onward = false;
        p.target = hit;
        p.path.clear ();
        const auto ground = world_ground ();
        const auto delta = plan (hit->at) - plan (origin);
        const auto reach = length (delta);
        if (reach < 1.f * u::m)
          return;
        // Prefer the requested bearing. Near a bank, take the nearest
        // open channel rather than setting a course across the land.
        const auto d = plan_value (direction_of (delta));
        const auto side = plan_unit_direction (Vec2 (-d.z (), d.x ()));
        meters_t best {};
        constexpr auto sounding = 1.f * u::m;
        for (int i : { 0, 1, -1, 2, -2, 3, -3 }) {
          const auto angle = i * .25f * u::rad;
          const auto step =
            along (direction_of (delta), sounding * libm::cos (angle)) +
            along (side, sounding * libm::sin (angle));
          auto at = plan (origin);
          for (auto run = sounding; run <= reach; run += sounding) {
            at = at + step;
            if (ground.water_depth (at) < .52f * u::m ||
                ground.frozen_water (at))
              break;
            const auto advance = run * libm::cos (angle);
            if (advance > best) {
              best = advance;
              p.path.assign (1, at_height (at, y_of (origin)));
            }
          }
          if (best + sounding > reach)
            break;
        }
        return;
      }
      // A moving pin on our own road steers by the lane, not by a chord
      // across the next bend. Keep the cursor (and any pass) between picks.
      if (!final && p.mode.way == Doing::Way::driving &&
          machine_kind (p.mode.machine).medium == Medium::land) {
        const auto ground = world_ground ();
        const auto& world = ground.generated;
        const auto here = plan (session ().subject_position ());
        const auto heading = session ().subject_heading ();
        const auto lane = RoadRide::along_road (world.roads (),
                                                world.road_surface (),
                                                ground.period (),
                                                here,
                                                heading,
                                                plan (hit->at));
        if (lane) {
          if (!p.road || p.road->road != lane->road ||
              p.road->forward != lane->forward) {
            p.road = lane;
            p.steering.parking = {};
            p.progress = {};
          }
          p.target = hit;
          p.path.clear ();
          p.search.cancel ();
          return;
        }
      }
      p.road.reset ();
      p.lead.reset ();
      if (p.mode == Doing::on_foot ())
        logic ().m_point_dir[1] = point_hand_aim (hit);
      // Tiny cursor shifts while stationary mustn't continually restart
      // an obstructed route which needs more than one planning interval.
      if (p.search.pending () && p.target &&
          (!final || p.mode != Doing::on_foot ()) &&
          gap (p.target->at, hit->at) <
            scaled_by ((final ? .15f : 1.65f) * u::m, travel.size))
        return;
      if (!final && p.age < p.route_blocked_until && p.target &&
          gap (p.target->at, hit->at) < scaled_by (.75f * u::m, travel.size))
        return;
      // A distant release can see beyond the checked stretch. Keep that
      // stretch through the taps instead of steering around a far obstacle
      // and immediately back. Leave room to stop after the handoff.
      if (final && p.mode.way == Doing::Way::driving && p.path.size () == 1 &&
          !p.search.pending ()) {
        const auto leg = plan (p.path.front ()) - plan (origin);
        const auto pin = plan (hit->at) - plan (origin);
        const auto speed = session ().subject_speed_kmh ();
        const auto braking = speed * speed / (2 * ride_style (p.pace).braking);
        if (length (leg) > 6.f * u::m &&
            length (pin) > length (leg) + braking &&
            dot (plan_value (direction_of (leg)),
                 plan_value (direction_of (pin))) > .99f) {
          p.target = hit;
          p.onward = true;
          return;
        }
      }
      // The camera follows the hiker. Sub-stride changes at the end
      // of a valid path needn't run the entire route search again.
      // Always pick the exact spot at release.
      if (final || !p.target || p.path.empty () || p.search.pending () ||
          gap (p.target->at, hit->at) > scaled_by (.25f * u::m, travel.size)) {
        p.target = hit;
        point_route (!final);
      }
    } else {
      p.road.reset ();
      p.lead.reset ();
    }
  }

  void MoppeGame::assist_road (const PlayPlan& plan, const InputFrame& input) {
    auto& p = m_point;
    const auto mode = logic ().m_doing;
    const auto& demo = m_demo.options ();
    const bool tracking = plan.pilot == Pilot::demo &&
                          (demo.automatic_road || demo.road_mark) &&
                          demo.name != "wheelie" && demo.name != "glide";
    const bool hands_off =
      (plan.pilot == Pilot::player || tracking) && plan.hands == Hands::world &&
      !input.following_path && input.drive >= .95f * control_signal[one] &&
      input.turn == control_signal_t {} && !input.run && !input.lean_back &&
      !input.use && !input.toggle_mount && !input.cycle_camera &&
      input.boost == proportion_t {} && !logic ().m_sand.active &&
      !logic ().m_riga.yard.sliding && mode.way == Doing::Way::driving &&
      mode.machine != Machine::snowmobile &&
      machine_kind (mode.machine).medium == Medium::land &&
      (!(mode.machine == Machine::bike || pedalled (mode)) ||
       session ().ridden_bike ().grounded ());
    if (p.assisting) {
      if (!hands_off || p.mode != mode || !p.lead || p.lead->end < 5.f * u::m ||
          p.lead->across > p.road->half_width + .5f * u::m)
        p.cancel_route ();
      return;
    }
    if (!hands_off || session ().subject_speed_kmh () < 10.f * u::km / u::h)
      return;
    const auto ground = world_ground ();
    const auto here = moppe::plan (session ().subject_position ());
    auto road = RoadRide::along_road (ground.generated.roads (),
                                      ground.generated.road_surface (),
                                      ground.period (),
                                      here,
                                      session ().subject_heading (),
                                      here);
    if (!road)
      return;
    p.cancel_route ();
    p.target.reset ();
    p.mode = mode;
    p.road = road;
    p.assisting = true;
  }

  void MoppeGame::stop_ride () {
    auto& p = m_point;
    if (p.stopping)
      return;
    auto& s = session ();
    const auto here = plan (s.subject_position ());
    const auto ground = world_ground ();
    const auto& world = ground.generated;
    // Forget the destination (including a posted itinerary) but keep a
    // tangent under the wheels to follow while they slow. Project the
    // current heading, never steer back towards the tap.
    const auto turn = p.steering.turn;
    p.cancel_route ();
    p.mode = logic ().m_doing;
    p.steering.turn = turn;
    p.target.reset ();
    p.last_click = -1.f * u::s;
    p.fast = false;
    if (machine_kind (p.mode.machine).medium == Medium::water)
      return;
    p.stopping = RideStop { .initial = s.subject_speed_kmh () };
    p.road = RoadRide::choose (world.roads (),
                               world.road_surface (),
                               ground.period (),
                               here,
                               s.subject_heading (),
                               here);
    if (p.road)
      p.walls.gather (world.road_surface (), ground.period (), here);
  }

  void MoppeGame::slow_ride (InputFrame& input,
                             seconds_t dt,
                             std::span<const MachineBody> traffic) {
    auto& p = m_point;
    auto& s = session ();
    auto& stop = *p.stopping;
    const auto machine = p.mode.machine;
    const auto body = s.machine_body (machine);
    const auto here = plan (body.position);
    const auto forward =
      dot (velocity_value (body.velocity), direction_value (body.forward)) *
      u::m / u::s;
    const speed_t speed = s.subject_speed_kmh ();
    const auto blocked = [&] (plan_position_t to) {
      const auto limit =
        traffic_limit (traffic,
                       machine,
                       body.position,
                       to,
                       speed,
                       {},
                       { s.animals ().animals (), places_period () });
      return limit && *limit < speed;
    };
    const auto velocity = plan (velocity_value (body.velocity));
    // Cover the actual sweep, including off-road stops and cars that
    // are sliding at an angle to the direction of their front wheels.
    bool urgent = blocked (
      here + plan_displacement (velocity.x () * u::m, velocity.z () * u::m));
    if (p.road && forward > 1.94f * u::m / u::s) {
      const auto ground = world_ground ();
      const auto& world = ground.generated;
      auto lane = p.road->follow (
        world.roads (), ground.period (), here, speed, p.pace, p.walls);
      if (lane && lane->across < p.road->half_width + .25f * u::m &&
          dot (plan_value (lane->way), plan (direction_value (body.forward))) >
            .8f) {
        const auto& surface = world.road_surface ();
        const auto deck =
          surface.nearest (here).bridge || surface.nearest (lane->aim).bridge;
        const auto size =
          logic ().m_customization.avatar.vehicle_scale (machine);
        const auto margin = scaled_by (RideStop::clearance (machine), size);
        auto aim = stop.aim (*p.road, *lane, margin, deck);
        if (stop.can_shift && !deck) {
          if (!p.walls.clear (here, aim, margin) || blocked (aim) ||
              !pointing_detail::clear (ground,
                                       ground.on_ground (here),
                                       ground.on_ground (aim),
                                       margin,
                                       riding_grade (machine),
                                       size)) {
            stop.can_shift = false;
            aim = stop.aim (*p.road, *lane, margin, deck);
          }
        }
        urgent |= blocked (aim);
        const auto toward =
          at_height (aim, y_of (body.position)) - body.position;
        if (length (aim - here) > .3f * u::m) {
          const auto angle = -yaw_between (body.forward, direction_of (toward));
          if (abs (angle) < .68f * u::rad)
            p.steering.drive (input,
                              { .angle = angle, .cruise = speed, .road = true },
                              speed,
                              dt,
                              machine);
        }
      } else {
        p.road.reset ();
      }
    }
    if (!stop.slow (input, forward, dt, urgent)) {
      p.cancel_route ();
      p.braking = true;
    }
  }

  void MoppeGame::steer_ride (InputFrame& input,
                              seconds_t dt,
                              std::span<const MachineBody> traffic,
                              proportion_t reveal) {
    MOPPE_PROFILE_ZONE ("point.ride");
    using namespace pointing_detail;
    auto& p = m_point;
    const auto size =
      logic ().m_customization.avatar.vehicle_scale (p.mode.machine);
    auto& s = session ();
    const auto here = s.subject_position ();
    const speed_t speed = s.subject_speed_kmh ();
    const auto rolling_back = [&] {
      if (p.mode.machine != Machine::bike && !pedalled (p.mode))
        return false;
      const auto body = s.machine_body (p.mode.machine);
      return dot (velocity_value (body.velocity),
                  direction_value (body.forward)) < -.25f;
    };
    const auto stopped = p.waiting;
    p.waiting = false;
    const auto give_way = [&] (speed_t& pace,
                               plan_position_t to,
                               std::optional<TrafficLane> lane = {}) {
      const auto headway =
        traffic_limit (traffic,
                       p.mode.machine,
                       here,
                       to,
                       speed,
                       lane,
                       { s.animals ().animals (), places_period () });
      if (!headway || *headway >= pace)
        return;
      pace = *headway;
      // A bike rocking at a standstill must not feather the throttle.
      p.waiting = *headway < (stopped ? 2.f : .82f) * u::m / u::s &&
                  speed < 1.7f * u::m / u::s;
      if (p.waiting)
        pace = {};
      p.progress.idle = {};
    };
    const auto park = [&] (ParkingMove move) {
      // The pin or the new lane can be in front of us while we need
      // room behind. Sweep the actual movement before applying power.
      const auto to = move.sweep (here, s.subject_heading (), speed);
      if (move.pace > speed_t {}) {
        const auto ground = world_ground ();
        const auto margin = scaled_by (1.07f * u::m, size);
        if (!p.walls.clear (plan (here), to, margin) ||
            !pointing_detail::clear (ground,
                                     ground.on_ground (plan (here)),
                                     ground.on_ground (to),
                                     margin,
                                     riding_grade (p.mode.machine),
                                     size)) {
          p.cancel_route ();
          p.braking = true;
          return;
        }
        give_way (move.pace, to);
      }
      p.steering.turn = {};
      move.drive (input, speed);
    };
    const auto aim_at = [&] (position_t goal) {
      return gap (goal, here) > .05f * u::m
               ? -yaw_between (s.subject_heading (), direction_of (goal - here))
               : radians_t {};
    };
    if (p.pull.dragging &&
        machine_kind (p.mode.machine).medium == Medium::water) {
      if (!p.path.empty ()) {
        const auto reach = gap (here, p.path.back ());
        RoadLead course { .end = reach,
                          .cruise = p.pull.speed_for (p.pace, reach, size) };
        course.helm (input, aim_at (p.path.back ()), speed);
      }
      return;
    }
    if (p.road && p.road->beside && !p.search.pending () && !p.path.empty () &&
        gap (here, p.path.front ()) < 8.f * u::m)
      point_route ();
    // Let a reversing car finish lining up and stop before the lane
    // controller can take over, even if its tail is on the tarmac.
    if (p.road && !p.steering.parking.manoeuvring ()) {
      const auto ground = world_ground ();
      p.lead = p.road->follow (ground.generated.roads (),
                               ground.period (),
                               plan (here),
                               speed,
                               p.pace,
                               p.walls);
      if (p.lead) {
        constexpr auto ease = .12f * proportion[one];
        p.lead->cruise -= portion (p.lead->cruise, portion (ease, reveal));
        if (p.pull.dragging && p.target) {
          const auto pull = gap (here, p.target->at);
          const auto pace = p.pull.speed_for (p.pace, pull, size);
          p.lead->cruise = std::min (p.lead->cruise, pace);
          p.pull.pace = p.lead->cruise;
        }
      }
      if (p.lead && p.road->joined && p.finish && !p.finish->crossed &&
          !p.road->off_course (*p.lead) &&
          p.invitation (m_director, *p.road->readout ()) ==
            Invitation::arrival) {
        p.finish->crossed = p.age;
        p.completed = p.road->route;
        p.choices.clear ();
      }
      if (p.road->route && p.road->route->water) {
        if (!p.lead || p.road->off_course (*p.lead)) {
          p.cancel_route ();
          return;
        }
        if (p.lead->helm (
              input, aim_at (at_height (p.lead->aim, y_of (here))), speed))
          return;
        // The helm measures progress along the lane. Allow for the
        // hull drifting abeam of the final sounding as it loses way.
        if (p.finish && p.finish->crossed &&
            length (terrain::torus_offset (
              plan (here), plan (p.finish->mark), ground.period ())) <
              PointPlay::line_length) {
          auto& line =
            p.mode.machine == Machine::boat ? p.boat_line : p.ski_line;
          line = p.finish->pier;
          p.road.reset ();
          p.lead.reset ();
          p.target.reset ();
        } else
          p.cancel_route ();
        return;
      }
      if (p.lead) {
        if (p.search.pending ())
          p.search.cancel ();
        p.path.clear ();
        auto& lane = *p.lead;
        RideAim plan { .range = lane.end,
                       .cruise = lane.cruise,
                       .pace = p.pace,
                       .stopping = true,
                       .road = true,
                       .guided = p.pull.dragging,
                       .rolling_back = rolling_back () };
        if (auto stop = p.approach_stop (plan.range)) {
          park_at_landing (*stop);
          return;
        }
        if (p.finish && p.finish->crossed && plan.range <= peel_off) {
          park_at_landing (moppe::plan (p.finish->mark));
          p.paused.reset ();
          return;
        }
        const auto turn = p.road->turn.advance (
          p.mode.machine, lane, s.subject_heading (), speed);
        if (!turn) {
          if (!traffic.empty () && !p.road->route)
            p.walls.gather (ground.generated.road_surface (),
                            ground.period (),
                            moppe::plan (here));
          p.road->overtake (lane,
                            ground.generated.roads (),
                            ground.period (),
                            s.machine_body (p.mode.machine),
                            speed,
                            traffic,
                            p.walls);
          give_way (plan.cruise,
                    lane.aim,
                    TrafficLane {
                      *p.road, ground.generated.roads (), ground.period () });
          lane.following = plan.cruise < lane.cruise;
        }
        plan.angle = aim_at (at_height (lane.aim, y_of (here)));
        // A collision or a jump far off the lane gives control back.
        if (p.road->off_course (lane) ||
            p.progress.road_stalled (dt, plan.angle, speed)) {
          p.cancel_route ();
          p.route_blocked_until = p.age + 2.4f * u::s;
        } else if (turn)
          park (*turn);
        else if (!p.steering.drive (input, plan, speed, dt, p.mode.machine)) {
          p.cancel_route ();
          p.braking = true;
        }
        return;
      }
    }
    const auto bend = std::clamp (speed * .32f * u::s,
                                  scaled_by (1.3f * u::m, size),
                                  scaled_by (3.2f * u::m, size));
    while (p.path.size () > 1 && gap (here, p.path.back ()) < bend) {
      p.path.pop_back ();
      p.progress = {};
    }
    if (p.path.empty ()) {
      if (p.pull.dragging || p.search.pending ()) {
        // No path to the moving target. Ease to a stop and try again
        // as the player sweeps the cursor back onto open ground.
        input.following_path = true;
        p.steering.turn *= decay (11.f / u::s, dt).numerical_value_in (one);
        input.turn = p.steering.turn;
        p.pull.pace = speed;
        if (speed > 1.5f * u::m / u::s && !rolling_back ())
          input.drive = -.6f * control_signal[one];
        else if (p.mode.machine == Machine::bike || pedalled (p.mode))
          input.run = true;
      }
      return;
    }
    const auto distance = gap (here, p.path.back ());
    const auto angle = aim_at (p.path.back ());
    if (p.progress.stalled (distance, dt, angle, speed)) {
      p.cancel_route ();
      p.route_blocked_until = p.age + 2.4f * u::s;
      p.braking = true;
      return;
    }
    // Give the rider a longer tether as the cursor moves farther away.
    // On release we brake into the last target, even on a long drag.
    const auto pull = gap (here, p.path.front ());
    const auto& style = ride_style (p.pace);
    constexpr auto parking_speed = 4.f * u::m / u::s;
    // Keep the throttle between taps, but brake for the release point
    // immediately if it lies within stopping distance.
    const auto continuing =
      p.pull.continuing ({ p.age, p.x, p.y }, platform::touch_controls ());
    const auto pace = p.paused     ? parking_speed
                      : continuing ? p.pull.speed_for (p.pace, pull, size)
                                   : style.cross_country;
    const auto last = p.path.size () == 1;
    RideAim aim { .angle = angle,
                  .range = distance,
                  .cruise = last ? pace : std::min (pace, 5.2f * u::m / u::s),
                  .stopping = last && !p.onward && !p.road && !p.pull.dragging,
                  .guided = continuing,
                  .rolling_back = rolling_back (),
                  .size = size };
    // A bend can appear or disappear on any replan. Ease the change in
    // pace before the turn and traffic limits, which still act immediately.
    if (continuing) {
      constexpr auto response = 9.f / u::s;
      // A distant bend needn't hold the rider at cornering speed.
      // Leave enough distance to slow into it at the selected pace.
      if (!last) {
        aim.cruise = std::min (pace,
                               sqrt (aim.cruise * aim.cruise +
                                     2 * style.braking * (distance - bend)));
      }
      const auto previous = p.pull.pace.value_or (speed);
      aim.cruise =
        previous + (aim.cruise - previous) *
                     smoothing_alpha (response, dt).numerical_value_in (one);
      p.pull.pace = aim.cruise;
    }
    // Never switch into reverse while a hand is pulling the tether.
    if (!p.pull.held) {
      const bool joining = last && p.road && !p.road->beside;
      if (auto move =
            p.steering.parking.advance (p.mode.machine, aim, speed, joining)) {
        park (*move);
        return;
      }
    } else
      p.steering.parking = {};
    give_way (aim.cruise, plan (p.path.back ()));
    if (!p.steering.drive (input, aim, speed, dt, p.mode.machine)) {
      p.braking = !p.search.pending ();
      p.path.clear ();
      p.steering = {};
    }
  }

}
