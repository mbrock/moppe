#include <moppe/environment.hh>
#include <moppe/game/affordances.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/directions.hh>
#include <moppe/game/fishing.hh>
#include <moppe/game/focus.hh>
#include <moppe/game/game.hh>
#include <moppe/game/pointing.hh>
#include <moppe/profile.hh>

namespace moppe::game {
  namespace pointing_detail {
    constexpr auto focus_time = .395f * u::s;
    constexpr auto horizon = 55.f * u::m;

    meters_t gap (position_t a, position_t b) {
      return length (plan (a) - plan (b));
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

    bool camp_offer (const Subject& item,
                     position_t at,
                     const Affordance& a,
                     const GameSession& session,
                     const Surroundings& around) {
      using V = Affordance::Verb;
      if (a.verb == V::lie_down)
        return std::holds_alternative<HungBed> (item);
      if (a.verb != V::cook || a.moment != Affordance::Moment::ordinary ||
          !std::holds_alternative<Campfire> (item))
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
      const auto v = position_value (tree.root) -
                     position_value (lens.camera.position);
      const auto& stem = direction_value (tree.axis);
      const auto& line = direction_value (ray);
      const auto c = dot (stem, line);
      const auto up = (c * dot (v, line) - dot (v, stem)) /
                      std::max (.0001f, 1.f - c * c);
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

    std::vector<HammockTie> partners (const WorldGround& ground,
                                      position_t at,
                                      std::uint32_t id) {
      return hammock_partners (
        ground.trunks.gather (at, 9.f * u::m), id, ground.elevation_field ());
    }

    // Sweep the same resident colliders as the walker, following the
    // ground in short chords so a ridge can't hide a rock behind it.
    bool clear (const WorldGround& ground,
                position_t a,
                position_t b,
                meters_t radius) {
      constexpr auto chord = 1.f * u::m;
      constexpr auto grade_limit = .77f * grade[one];
      constexpr auto ford = .38f * u::m;
      const auto low =
        displacement (meters_t {}, radius + .12f * u::m, meters_t {});
      const auto high = displacement (
        meters_t {}, std::max (radius, 1.25f * u::m), meters_t {});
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
                .05f * u::m ||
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
    return doing == Doing::on_foot () ||
           (doing.way == Doing::Way::driving &&
            machine_kind (doing.machine).medium == Medium::land);
  }

  bool MoppeGame::point_view () const {
    return m_pointer_free && can_point () && logic ().m_cam_mode == CAM_CHASE;
  }

  bool MoppeGame::pointer_free () const {
    if (!m_ready || !m_point.enabled)
      return m_pointer_free;
    return point_view () || m_point.released;
  }

  bool MoppeGame::pointing () const {
    return m_ready && !logic ().m_game_over && !overlay_open () &&
           play_plan ().scene == PlayScene::point;
  }

  std::optional<MoppeGame::PointTarget> MoppeGame::point_target () const {
    using namespace pointing_detail;
    if (!m_point.view)
      return {};
    const auto& state = logic ();
    const bool foot = state.m_doing == Doing::on_foot ();
    const auto& camp = state.m_camp;
    const auto& line = state.m_fishing.line;
    if (foot && !camp.resting) {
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
    const auto ray = lens.ray (m_point.x, m_point.y);
    const auto ground = world_ground ();
    std::optional<PointTarget> hit;
    auto depth = horizon;
    constexpr auto stride = .4f * u::m;
    const auto probe = [&] (meters_t d) {
      return offset (eye, along (ray, d));
    };
    const auto below = [&] (meters_t d) {
      const auto p = probe (d);
      const auto xz = plan (p);
      if (y_of (p) <= y_of (ground.on_ground (xz)))
        return true;
      return foot && y_of (p) <= terrain::surface_elevation_value (
                                   ground.still_water (xz)) *
                                   u::m;
    };
    for (auto d = stride; d <= horizon; d += stride) {
      if (!below (d))
        continue;
      auto lo = d - stride;
      depth = d;
      for (int i = 0; i < 8; ++i) {
        const auto mid = (lo + depth) * .5f;
        (below (mid) ? depth : lo) = mid;
      }
      hit = PointTarget { probe (depth), {} };
      break;
    }
    if (foot && hit) {
      const auto mark = plan (hit->at);
      const auto level =
        terrain::surface_elevation_value (ground.still_water (mark)) * u::m;
      // The road deck and the ice sheet are both solid underfoot.
      if (level - y_of (ground.on_ground (mark)) >= fishing_depth &&
          !ground.frozen_water (mark)) {
        const auto aim = at_height (mark, level);
        // A ray into open water isn't a move to the bottom. Keep the
        // depth for picking boats and floats even with no bank in reach.
        hit.reset ();
        const auto& walker = session ().walker ();
        if (!line_out (line) && !camp.resting && !walker.swimming ())
          if (auto cast = fishing_bank (ground, walker.position (), aim))
            hit = PointTarget { aim, *cast };
      }
    }
    // A small screen-space allowance makes even a single cap selectable.
    // Cap the angular reach of the mouse on short windows. Otherwise
    // a cap metres away from the ray can steal a click on the ground.
    const auto slop = std::clamp (.048f * lens.cy, 7.f * u::pt, 13.f * u::pt);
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
    if (!camp.resting && !m_point.pull.dragging) {
      // Each plank points out sideways from the post. Test the actual
      // dimensions of the wood, always in the player's current image.
      const auto timber = m_signs.timber ();
      for (std::size_t i = 0; i < timber.size (); ++i) {
        const auto& post = timber[i];
        const auto base =
          terrain::nearest_image (post.foot, eye, ground.period ());
        if (gap (base, session ().subject_position ()) > scan_reach)
          continue;
        const PointTarget target { base, Signpost { i } };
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
        offer (target, .41f * u::m, anchor_of (base, *target.item));
        offer (target,
               .42f * u::m,
               at_height (plan (base), y_of (base) + .64f * u::m));
      }
    }
    if (!foot) {
      // Keep pulling toward the horizon if a crest takes the cursor off
      // the ground. A click in the sky does not start a journey.
      if (!hit && m_point.pull.dragging)
        hit = PointTarget { ground.on_ground (plan (probe (horizon))), {} };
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
      if (camp.hung && camp.place_rest.kind == PlaceRest::Kind::none)
        instant (offset (hammock_middle (camp.hammock),
                         displacement (Vec3 (0, -.62f, 0))),
                 1.1f * u::m,
                 Affordance::Verb::get_up);
      return hit && hit->in_hand ? hit : std::nullopt;
    }
    if (camp.pan.on) {
      instant (offset (camp.pan.place, displacement (Vec3 (0, .48f, 0))),
               .48f * u::m,
               Affordance::Verb::cook);
    }
    if ((line.phase == Line::Phase::waiting ||
         line.phase == Line::Phase::biting) &&
        !line.from_boat)
      instant (line.bobber, .43f * u::m, Affordance::Verb::tend_line);
    if (hit && hit->in_hand)
      return hit;
    if (camp.hung) {
      const auto seat = offset (hammock_middle (camp.hammock),
                                displacement (Vec3 (0, -.52f, 0)));
      const auto along_bed = hammock_along (camp.hammock);
      for (int i = -2; i <= 2; ++i)
        offer ({ seat, HungBed {} },
               .51f * u::m,
               offset (seat, along (along_bed, i * .47f * u::m)));
    }
    if (!camp.pan.on) {
      const bool food = state.m_basket.used < state.m_basket.picked.size () ||
                        state.m_basket.eggs > 0 ||
                        state.m_fishing.creel.kept () > 0;
      const auto hearth = [&] (position_t at, proportion_t burn) {
        if (burn <= .5f * proportion[one])
          return;
        const Campfire fire { food };
        offer ({ at, fire }, .64f * u::m, anchor_of (at, fire));
      };
      hearth (camp.hearth, fire_burn (camp, state.m_total_time));
      for (const auto& peer : surroundings ().companions)
        if (peer.hearth_laid)
          hearth (peer.hearth, peer.fire_burn);
    }
    const auto self = offset (session ().walker ().position (),
                              displacement (Vec3 (0, 1.15f, 0)));
    offer ({ self, Backpack {} }, .37f * u::m);
    for_each_machine (
      session ().fleet (), [&] (Machine m, const Drivable auto& body) {
        if (m == Machine::jeep && logic ().m_jeep_in_pickup)
          return;
        const auto& kind = machine_kind (m);
        const auto near = [&] (position_t p) {
          return terrain::nearest_image (p, eye, ground.period ());
        };
        const PointTarget door { near (body.point (kind.reach_from)), m };
        offer (door, 1.f * u::m);
        for (const auto& bumper : kind.bumpers)
          offer (door, bumper.radius, near (body.point (bumper.centre)));
      });
    for (auto i : m_mushrooms.within (eye, horizon))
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
    if ((!hit || !hit->item) && !camp.hung && !line_out (line) &&
        !m_point.pull.dragging) {
      // Only gather cells along the pick. Bearing trees are fairly thin,
      // so allow a little extra space, less than for the second strap.
      const auto midway = .5f * depth;
      const auto stems = ground.trunks.gather (probe (midway),
                                                midway + 1.f * u::m);
      const auto walker = session ().subject_position ();
      const auto sight = dot (position_value (walker) - position_value (eye),
                              direction_value (lens.ahead)) *
                         u::m;
      const auto ahead = dot (direction_value (ray), direction_value (lens.ahead));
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
          hit = PointTarget {
            first->point (1.45f * u::m),
            HammockTree { first->tree_index,
                          static_cast<render::ForestSpecies> (first->species),
                          std::move (choices) }
          };
      }
    }
    return hit;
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
    camera.position =
      pointing_detail::offset (camera.position, m_point.shoulder * blend);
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

  bool MoppeGame::target_present (const PointTarget& target) const {
    if (!target.item)
      return true;
    const auto& item = *target.item;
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
      const auto live = pointing_detail::partners (world_ground (),
                                                   target.at,
                                                   tree->id);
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
    if (std::holds_alternative<Campfire> (item)) {
      const auto lit = [&] (position_t at, proportion_t burn) {
        return burn > .5f * proportion[one] &&
               pointing_detail::gap (at, target.at) < .15f * u::m;
      };
      if (lit (camp.hearth, fire_burn (camp, logic ().m_total_time)))
        return true;
      for (const auto& peer : surroundings ().companions)
        if (peer.hearth_laid && lit (peer.hearth, peer.fire_burn))
          return true;
      return false;
    }
    if (std::holds_alternative<FishingSpot> (item))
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

  void MoppeGame::open_pack (bool pad) {
    auto& p = m_point;
    p.cancel_route ();
    p.target.reset ();
    p.orbiting = false;
    m_live_input.clear ();
    p.hovering = false;
    m_letters.dismiss ();
    auto pack = pack_for (session (), world_ground (), surroundings ());
    pack.letters = m_letters.read ();
    m_interaction.show (Backpack {}, std::move (pack));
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
    const auto around = surroundings ();
    auto& s = session ();
    for (const auto& a : affordances (s, surface (), &around)) {
      if (!pointing_detail::camp_offer (*target.item, target.at, a, s, around))
        continue;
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

  void MoppeGame::finish_interaction (bool accept) {
    auto& wheel = m_heads_up.wheel;
    auto& p = m_point;
    const bool pad = wheel.controller ();
    const auto trees = m_interaction.trees ();
    if (!interaction_present ())
      m_interaction.withdraw ();
    else if (trees) {
      if (!accept)
        m_interaction.withdraw ();
      else if (!p.view || !m_interaction.tie (
                            trees,
                            pointing_detail::pointed_partner (
                              { *p.view, *m_renderer }, p.x, p.y, *trees)))
        return;
    } else if (!m_interaction.answer (
               wheel.sheet (), accept ? wheel.index () : wheel.count () - 1))
      return;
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
    case Decision::walk:
    case Decision::use:
      if (p.target) {
        if (choice.kind == Decision::use && begin_camp_view (*p.target))
          break;
        if (choice.kind == Decision::walk && p.target->item) {
          if (const auto* spot = std::get_if<FishingSpot> (&*p.target->item))
            p.target->at = spot->bank;
          p.target->item.reset ();
        }
        point_route ();
      }
      break;
    case Decision::ride:
    case Decision::pin:
      m_heads_up.map.set_route (choice.route);
      if (p.cruise && choice.kind == Decision::ride) {
        const auto* story = environment ("MOPPE_STORY");
        if (story && std::string_view (story) == "postcard")
          m_letters.carry (Letter::postcard, Reading::reel, logic ());
      }
      m_letters.address (choice.route);
      p.hovering = false;
      p.target.reset ();
      if (choice.kind == Decision::pin) {
        m_heads_up.map.show_route (plan (session ().subject_position ()));
        m_heads_up.map_pointer.reset ();
        m_heads_up.map_dragging = false;
      } else if (choice.route && logic ().m_doing != Doing::on_foot ()) {
        const auto ground = world_ground ();
        p.cancel_route ();
        p.road = RoadRide::from_post (choice.route, ground.period ());
        if (p.road) {
          const auto first = choice.route->line.points.front ();
          p.target = PointTarget { ground.on_ground (first), {} };
          p.last_click = -1.f * u::s;
          p.fast = false;
          point_route ();
        }
      }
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
      p.target = PointTarget { hammock_middle (choice.hammock), choice.hammock };
      p.fast = false;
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
    for (const auto& a : affordances (session (), surface (), &around))
      if (a.same_offer (offered)) {
        perform (session (), surface (), &around, a);
        return;
      }
  }

  std::optional<Hud::PromptHit> MoppeGame::pointed_prompt () const {
    if (logic ().m_doing != Doing::on_foot ())
      return {};
    const auto hit = m_heads_up.prompt_hit ();
    if (hit && hit->contains (m_point.x, m_point.y))
      return hit;
    return {};
  }

  void MoppeGame::point_click () {
    auto& p = m_point;
    if (m_interaction.trees ()) {
      finish_interaction (true);
      return;
    }
    if (const auto prompt = pointed_prompt ()) {
      if (prompt->action) {
        p.cancel_route ();
        take_offer (*prompt->action);
      }
      return;
    }
    // A second tap changes the pace, even if the moving camera now
    // puts a different part of the world under the pointer.
    constexpr auto double_time = .42f * u::s;
    constexpr auto slop = 16.f * u::pt;
    const auto foot = logic ().m_doing == Doing::on_foot ();
    if ((!p.path.empty () || p.road || p.search.pending ()) && p.target &&
        !p.target->item && p.age - p.last_click <= double_time &&
        hypot (p.x - p.last_x, p.y - p.last_y) <= slop) {
      p.fast = true;
      if (!foot)
        p.pull.press (p.x, p.y);
      p.last_click = p.age;
      return;
    }
    auto hit = point_target ();
    if (!hit) {
      // The gesture can still sweep down from the horizon.
      if (!foot) {
        p.mode = logic ().m_doing;
        p.pull.press (p.x, p.y);
      }
      return;
    }
    p.cancel_route ();
    if (hit->in_hand) {
      if (!hit->in_hand->refused)
        take_offer (*hit->in_hand);
      return;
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
                                 !foot);
        if (sign->guide->ways.empty ())
          return;
        p.mode = logic ().m_doing;
        p.braking = !foot;
      }
    }
    p.target = hit;
    p.fast = false;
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
      return;
    }
    p.last_click = p.age;
    p.last_x = p.x;
    p.last_y = p.y;
    if (!foot) {
      p.pull.press (p.x, p.y);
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

  void MoppeGame::point_route () {
    auto& p = m_point;
    p.mode = logic ().m_doing;
    const bool foot = p.mode == Doing::on_foot ();
    const auto radius = foot                              ? .43f * u::m
                        : p.mode.machine == Machine::bike ? .94f * u::m
                                                          : 1.55f * u::m;
    const auto& action = p.target->item;
    const auto reach = !action ? .24f * u::m
                       : std::holds_alternative<Machine> (*action)
                         ? 1.5f * u::m
                         : .65f * u::m;
    MOPPE_PROFILE_ZONE ("point.route");
    const auto ground = world_ground ();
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
                                 p.fast,
                                 p.walls);
        if (p.lead)
          return;
        const auto entry = p.road->approach (
          world.roads (), ground.period (), here, p.walls, radius);
        p.target->at = ground.on_ground (entry);
      }
    }
    const auto* spot = action ? std::get_if<FishingSpot> (&*action) : nullptr;
    const auto end = spot ? spot->bank : ground.on_ground (plan (p.target->at));
    p.search.cancel ();
    p.braking = false;
    if (pointing_detail::gap (start, end) <= reach ||
        ((foot || p.walls.clear (plan (start), plan (end), radius)) &&
         pointing_detail::clear (ground, start, end, radius))) {
      p.path.assign (1, end);
    } else {
      // Keep following the last viable chord during a short replan.
      // A sharp sweep must not keep pulling toward a stale destination.
      if (!p.road && !p.path.empty () &&
          pointing_detail::gap (p.path.front (), end) > 8.f * u::m)
        p.path.clear ();
      p.search.begin (start, end, radius, reach);
    }
    p.progress = {};
  }

  void MoppeGame::advance_route () {
    MOPPE_PROFILE_ZONE ("point.detour");
    auto& p = m_point;
    const auto ground = world_ground ();
    auto result = p.search.advance (
      [&] (plan_position_t q) { return ground.on_ground (q); },
      [&] (position_t a, position_t b, meters_t radius) {
        return (p.mode == Doing::on_foot () ||
                p.walls.clear (plan (a), plan (b), radius)) &&
               pointing_detail::clear (ground, a, b, radius);
      });
    if (!result)
      return;
    p.path = std::move (*result);
    if (p.path.empty ()) {
      p.road.reset ();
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
    if (p.reel)
      point_reel (dt);
    if (p.cruise)
      cruise_reel (dt);
    const auto& wheel = m_heads_up.wheel;
    const bool examining = wheel.sheet () && p.target.has_value ();
    const auto ease = p.shoulder.magnitude () > meters_t {} ? .68f : 1.f;
    p.focusing = std::clamp (p.focusing + ease * (examining ? dt : -1.32f * dt),
                             seconds_t {},
                             focus_time);
    if (p.reel && p.age > 19.f * u::s && p.age < 22.f * u::s)
      input.look_yaw = -.42f * u::rad / u::s * dt;
    auto& s = session ();
    const bool foot = logic ().m_doing == Doing::on_foot ();
    const auto here = s.subject_position ();
    const auto heading = s.subject_heading ();
    const bool manual =
      input.turn != control_signal_t {} || input.drive != control_signal_t {} ||
      input.toggle_mount || input.use ||
      (!foot && (input.run || input.boost > .1f * proportion[one]));
    // The road film and the brief live arrival shot only borrow the
    // lens. Keep the driver's route and brake while the picture runs.
    const bool postcard =
      m_letters.filming () && m_letters.carried () == Letter::postcard;
    if (manual || (!pointing () && !postcard) || p.mode != logic ().m_doing ||
        input.cycle_camera || (foot && input.hang_hammock)) {
      if (m_interaction.trees ())
        m_interaction.withdraw ();
      p.cancel_route ();
    } else if (m_interaction.trees () && !interaction_present ())
      m_interaction.withdraw ();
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
    if (orbit != s.orbit.has_value () || (p.released && can_point ())) {
      p.released = p.orbiting = false;
      sync_pointer_capture ();
    }
    if (!orbit) {
      s.orbit.reset ();
    } else {
      s.orbit_zoom +=
        (p.zoom - s.orbit_zoom) *
        smoothing_alpha (11.f / u::s, dt).numerical_value_in (one);
      if (!s.orbit)
        s.orbit = heading;
      p.idle += dt;
      auto pan = input.look_yaw;
      input.look_yaw = {};
      constexpr auto hold = 1.8f * u::s;
      if (pan != radians_t {})
        p.idle = {};
      else if (p.idle > hold && !foot &&
               s.subject_speed_kmh () > 3.f * u::km / u::h)
        pan = -yaw_between (*s.orbit, heading) *
              smoothing_alpha (1.6f / u::s, dt).numerical_value_in (one);
      *s.orbit =
        unit_direction (normalized (yawed (direction_value (*s.orbit), -pan)));
      if (manual && foot)
        s.walker ().turn_by (-yaw_between (heading, *s.orbit));
    }
    if (p.search.pending ())
      advance_route ();
    if (!foot && examining && p.mode == logic ().m_doing)
      p.braking = true;
    if (p.focusing > .24f * u::s && !p.braking)
      return;
    if (!foot) {
      if (p.pull.held || p.road || p.search.pending () || !p.path.empty ())
        steer_ride (input, dt, traffic);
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
    const bool last = p.path.size () == 1;
    const auto& action = p.target->item;
    const auto* fish =
      last && action ? std::get_if<FishingSpot> (&*action) : nullptr;
    const bool ready = fish && dist <= .32f * u::m;
    const auto goal =
      last && action && (!fish || ready) ? p.target->at : p.path.back ();
    const auto toward = goal - here;
    const auto angle = gap (goal, here) > .01f * u::m
                         ? -yaw_between (heading, direction_of (toward))
                         : radians_t {};
    constexpr auto turn_rate = 4.6f * u::rad / u::s;
    const radians_t limit = turn_rate * dt;
    s.walker ().turn_by (std::clamp (angle, -limit, limit));
    if (ready) {
      // Walk to the bank, then turn in place and aim at the actual pick.
      // An aimed cast shares the ordinary water, hand and tackle checks.
      if (abs (angle) > .066f * u::rad)
        return;
      auto directed = around;
      directed.cast_aim = p.target->at;
      for (const auto& a : affordances (s, surface (), &directed))
        if (a.verb == Affordance::Verb::cast && !a.refused) {
          perform (s, surface (), &directed, a);
          break;
        }
      p.path.clear ();
      return;
    }
    const auto* trees = last && action ? std::get_if<HammockSite> (&*action)
                                       : nullptr;
    if (last && action && !fish &&
        gap (goal, here) < (trees ? 1.15f : 5.f) * u::m) {
      if (!target_present (*p.target)) {
        p.path.clear ();
        return;
      }
      using V = Affordance::Verb;
      const auto* vehicle = std::get_if<Machine> (&*action);
      const auto* cap = std::get_if<Specimen> (&*action);
      const auto* box = std::get_if<NestBox> (&*action);
      auto directed = around;
      if (trees)
        directed.hammock_aim = *trees;
      for (const auto& a : affordances (s, surface (), &directed)) {
        if ((vehicle && a.verb == V::take && a.machine == *vehicle) ||
            (cap && a.verb == V::pick && a.object == cap->site) ||
            (box && a.verb == V::take_egg && a.object == box->site) ||
            (a.verb == V::hang_hammock && trees) ||
            camp_offer (*action, p.target->at, a, s, around)) {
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
    constexpr auto arrive = .27f * u::m;
    if (dist <= arrive) {
      if (!last || !action) {
        p.path.pop_back ();
        p.progress = {};
      }
    } else if (abs (angle) < .65f * u::rad) {
      input.drive = 1.f * control_signal[one];
      input.run = p.fast;
    }
  }

  void MoppeGame::release_ride (points_t x, points_t y) {
    auto& p = m_point;
    if (!m_ready || !pointing () || p.mode != logic ().m_doing) {
      p.cancel_route ();
      return;
    }
    p.x = x;
    p.y = y;
    p.pull.update (x, y, p.road.has_value (), seconds_t {});
    // A drag leaves a finite destination even if a road happens to
    // cross the release point. Rejoining a road takes a deliberate tap.
    if (p.pull.dragging) {
      pull_target (true);
      p.last_click = -1.f * u::s;
    }
    p.pull.release ();
  }

  void MoppeGame::pull_target (bool final) {
    using namespace pointing_detail;
    auto& p = m_point;
    if (!final) {
      // The player can change direction before the next tracking tick.
      // Give a pending detour some time, but let a clear road or a
      // deliberate sweep react to this very input frame.
      const auto shift = hypot (p.x - p.pull.x, p.y - p.pull.y);
      if (p.search.pending ()
            ? p.pull.until_plan > -.075f * u::s && shift < 18.f * u::pt
            : p.pull.until_plan > seconds_t {} && shift < 4.f * u::pt)
        return;
    }
    p.road.reset ();
    p.lead.reset ();
    if (const auto hit = point_target ()) {
      // Tiny cursor shifts while stationary mustn't continually restart
      // an obstructed route which needs more than one planning interval.
      if (p.search.pending () && p.target &&
          gap (p.target->at, hit->at) < (final ? .15f : 1.65f) * u::m)
        return;
      p.target = hit;
      point_route ();
    }
    // A clear chord is inexpensive. Bound the more involved search
    // around trees, rocks, water and sharp changes of slope.
    p.pull.x = p.x;
    p.pull.y = p.y;
    p.pull.until_plan = .045f * u::s;
  }

  void MoppeGame::steer_ride (InputFrame& input,
                              seconds_t dt,
                              std::span<const MachineBody> traffic) {
    MOPPE_PROFILE_ZONE ("point.ride");
    using namespace pointing_detail;
    auto& p = m_point;
    auto& s = session ();
    const auto here = s.subject_position ();
    const speed_t speed = s.subject_speed_kmh ();
    p.pull.update (p.x, p.y, p.road.has_value (), dt);
    if (p.pull.dragging) {
      p.braking = false;
      pull_target (false);
    }
    const auto stopped = p.waiting;
    p.waiting = false;
    const auto give_way = [&] (speed_t& pace, plan_position_t to) {
      const auto headway =
        traffic_limit (traffic, p.mode.machine, here, to, speed);
      if (!headway || *headway >= pace)
        return;
      pace = *headway;
      // A bike rocking at a standstill must not feather the throttle.
      p.waiting = *headway < (stopped ? 2.f : .82f) * u::m / u::s &&
                  speed < 1.7f * u::m / u::s;
      if (p.waiting)
        pace = {};
      p.blocked = p.progress.idle = {};
    };
    const auto park = [&] (ParkingMove move) {
      // The pin or the new lane can be in front of us while we need
      // room behind. Sweep the actual movement before applying power.
      const auto to = move.sweep (here, s.subject_heading (), speed);
      if (move.pace > speed_t {}) {
        const auto ground = world_ground ();
        constexpr auto margin = 1.07f * u::m;
        if (!p.walls.clear (plan (here), to, margin) ||
            !pointing_detail::clear (ground,
                                     ground.on_ground (plan (here)),
                                     ground.on_ground (to),
                                     margin)) {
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
    if (p.road && p.road->beside && !p.search.pending () && !p.path.empty () &&
        gap (here, p.path.front ()) < 8.f * u::m)
      point_route ();
    if (p.road) {
      const auto ground = world_ground ();
      p.lead = p.road->follow (ground.generated.roads (),
                               ground.period (),
                               plan (here),
                               speed,
                               p.fast,
                               p.walls);
      if (p.lead) {
        if (p.search.pending ())
          p.search.cancel ();
        p.path.clear ();
        const auto& lane = *p.lead;
        const auto aim = at_height (lane.aim, y_of (here));
        RideAim plan { .angle = aim_at (aim),
                       .range = lane.end,
                       .cruise = lane.cruise,
                       .stopping = true,
                       .road = true };
        const auto turn = p.road->turn.advance (
          p.mode.machine, lane, s.subject_heading (), speed);
        if (!turn)
          give_way (plan.cruise, lane.aim);
        p.blocked = speed < .42f * u::m / u::s ? p.blocked + dt : seconds_t {};
        // A collision or a jump far off the lane gives control back.
        if (lane.across > p.road->half_width + 7.f * u::m ||
            p.blocked > 2.8f * u::s)
          p.cancel_route ();
        else if (turn)
          park (*turn);
        else if (!p.steering.drive (input, plan, speed, dt, p.mode.machine)) {
          p.cancel_route ();
          p.braking = true;
        }
        return;
      }
    }
    const auto bend =
      std::clamp (speed * .32f * u::s, 1.3f * u::m, 3.2f * u::m);
    while (p.path.size () > 1 && gap (here, p.path.back ()) < bend) {
      p.path.pop_back ();
      p.progress = {};
    }
    if (p.path.empty ()) {
      if (p.pull.dragging || p.search.pending ()) {
        // No path to the moving target. Ease to a stop and try again
        // as the player sweeps the cursor back onto open ground.
        input.following_path = true;
        if (speed > 1.5f * u::m / u::s)
          input.drive = -.6f * control_signal[one];
      }
      return;
    }
    const auto distance = gap (here, p.path.back ());
    const auto angle = aim_at (p.path.back ());
    if (p.progress.stalled (distance, dt, angle, speed)) {
      p.cancel_route ();
      p.braking = true;
      return;
    }
    // Give the rider a longer tether as the cursor moves farther away.
    // On release we brake into the last target, even on a long drag.
    const auto pull = gap (here, p.path.front ());
    const auto slack = smoothstep (1.2f, 19.f, meters_value (pull));
    const speed_t pace = (p.pull.dragging ? (p.fast ? 18.f : 14.f) * slack
                          : p.fast        ? 12.f
                                          : 7.4f) *
                         u::m / u::s;
    const auto last = p.path.size () == 1;
    RideAim aim { .angle = angle,
                  .range = distance,
                  .cruise = last ? pace : std::min (pace, 5.2f * u::m / u::s),
                  .stopping = last && !p.road && !p.pull.dragging };
    // Never switch into reverse while a hand is pulling the tether.
    if (!p.pull.held) {
      if (auto move = p.steering.parking.advance (p.mode.machine, aim, speed)) {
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
