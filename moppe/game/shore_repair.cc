#include <moppe/game/shore_repair.hh>

#include <moppe/carpentry/brygga.hh>
#include <moppe/game/affordances.hh>
#include <moppe/game/boatyard.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/shared/walker_pose.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  position_t ShoreRepair::carried_top (const WalkerPose& walker,
                                       const Jetty& pier) const {
    // Scale the reach to the near edge, never the timber beyond it.
    const auto size = stature.numerical_value_in (one);
    const auto lip = (pier.fitted->pitch () - carpentry::Brygga::joint) / 2;
    return SiteFrame { walker.position, spatial::level_dir (walker.heading) }
      .world (displacement ({},
                            1.031f * size * u::m + carpentry::Brygga::plank / 2,
                            .37f * size * u::m + lip));
  }

  bool ShoreRepair::deliver (const Jetty& pier) {
    if (place != Place::absent || !pier.fitted || !pier.fitted->missing_end ())
      return false;
    place = Place::loose;
    station = .49f * u::m;
    age = WalkerPose::pick_time;
    return true;
  }

  bool ShoreRepair::prepare (const Boatyard& yard, const Jetty& pier) {
    if (!yard.workshop || !yard.jetty.fitted || !deliver (pier))
      return false;
    place = Place::bench;
    return true;
  }

  std::optional<ShoreRepair::Rest> ShoreRepair::resting () const {
    // At the bottom of the stoop the hands meet the board. Only a
    // board on the receiving pier can change its walkable surface.
    const auto at = support ();
    if (at != Place::loose && at != Place::fastened)
      return std::nullopt;
    const bool held = place == Place::carried ? age >= touch : age < touch;
    if (held)
      return std::nullopt;
    return Rest { station, at == Place::fastened };
  }

  namespace repair {
    position_t cargo (const mov::Boat& boat) {
      return boat.point (
        displacement (-.40f * u::m, .408f * u::m, .79f * u::m));
    }

    namespace {
      using Place = ShoreRepair::Place;
      using Verb = Affordance::Verb;

      bool carry_clear (ShoreRepair& board,
                        const WalkerPose& walker,
                        const mov::MoverScene& scene,
                        const Surroundings& here) {
        if (board.age < WalkerPose::pick_time)
          return true;
        const auto top = board.carried_top (walker, *here.pier);
        const auto start = terrain::nearest_image (
          board.last_top.value_or (top), top, here.places->period);
        const displacement_t travel = top - start;
        const auto& fit = *here.pier->fitted;
        const auto radius = fit.plank / 2;
        const auto lip = (fit.pitch () - fit.joint) / 2;
        const auto forward = spatial::level_dir (walker.heading);
        const auto end =
          along (spatial::left_of (forward), fit.half_width - radius);
        // Sweep out from the carrier, then along both halves of the
        // timber. A turn or a fresh pickup can put an end deep inside a
        // wall, where an overlap query no longer gives a mover plane.
        const auto mid = displacement ({}, -radius, {});
        const auto edge = along (forward, lip - radius);
        const auto reach = top - walker.position;
        const auto back = displacement (x_of (reach), {}, z_of (reach));
        const auto blocked =
          [&] (displacement_t a, displacement_t b, displacement_t travel) {
            return scene.cast_mover (top, a, b, radius, travel) <
                   1.f * proportion[one];
          };
        if (blocked (mid - back, mid - back, back + edge) ||
            blocked (mid - edge, mid + edge, end) ||
            blocked (mid - edge, mid + edge, -end))
          return false;
        if (travel != displacement_t {})
          for (int i = -2; i <= 2; ++i) {
            const auto row = mid + edge * i / 2;
            if (scene.cast_mover (start, row - end, row + end, radius, travel) <
                1.f * proportion[one])
              return false;
          }
        board.last_top = top;
        return true;
      }

      bool free_hands (const GameSession& session) {
        const auto& logic = session.logic ();
        return logic.m_doing == Doing::on_foot () && !logic.m_camp.resting &&
               !session.walker ().swimming () && !logic.m_fire_hose &&
               session.carry.load == Load::none && !session.carry.carried_by &&
               !session.hauling () && !line_out (logic.m_fishing.line);
      }

      std::optional<displacement_t>
      on_deck (const Jetty& j, position_t feet, plan_extent_t period) {
        const auto p = SiteFrame { j.root, j.out }.local (feet, period);
        if (!j.fitted || abs (y_of (p)) > .48f * u::m ||
            abs (x_of (p)) > j.half_width + .08f * u::m ||
            z_of (p) < -.63f * u::m || z_of (p) > j.length)
          return std::nullopt;
        return p;
      }

      // The boat can lie bow in or bow out. Prefer a step on real
      // decking, clear of the bollard, lantern and the missing tread.
      std::optional<position_t> alongside (const mov::Boat& boat,
                                           const Jetty& pier,
                                           plan_extent_t period) {
        if (!pier.fitted || boat.velocity ().magnitude () > .32f * u::m / u::s)
          return std::nullopt;
        const SiteFrame site { pier.root, pier.out };
        const auto helm = boat.helm_seat ();
        const auto p = site.local (helm, period);
        const auto off = abs (x_of (p)) - pier.half_width;
        if (off < .28f * u::m || off > 1.64f * u::m ||
            abs (y_of (p)) > .96f * u::m || z_of (p) < .7f * u::m ||
            z_of (p) > pier.length + 1.36f * u::m)
          return std::nullopt;
        const auto cargo_at = site.local (cargo (boat), period);
        const auto z = std::clamp (z_of (cargo_at),
                                   .15f * u::m,
                                   pier.fitted->floor_length () - .96f * u::m);
        const auto x = (x_of (p) > meters_t {} ? 1.f : -1.f) *
                       (pier.half_width - .275f * u::m);
        const auto step = site.world (displacement (x, .025f * u::m, z));
        return terrain::nearest_image (step, helm, period);
      }

      // Check the last little way by hand when stepping onto a pier.
      // Let the hull rise and settle as the helmsman's weight comes off.
      // Dragging it off again or starting the motor releases the hold.
      void
      check_way (GameSession& session, const Surroundings& here, seconds_t dt) {
        auto& boat = session.boat ();
        if (boat.asleep () || session.hauling () || !boat.state ().parked ||
            !landing (boat, here))
          return;
        auto v = boat.velocity ();
        velocity_value (v)[1] = 0.f;
        if (v.magnitude () < .012f * u::m / u::s)
          return;
        const auto arrest = std::min (1.f, scalar_value (dt / (.15f * u::s)));
        const auto tie =
          boat.point (displacement ({}, .27f * u::m, .6f * u::m));
        boat.push (tie,
                   quantity_cast<isq::impulse> (-v * boat.mass () * arrest));
      }

      bool can_transfer (const GameSession& session,
                         const Jetty& j,
                         plan_extent_t period) {
        const auto feet = session.walker ().position ();
        if (!on_deck (j, feet, period))
          return false;
        const auto step = alongside (session.boat (), j, period);
        return step && length (terrain::torus_offset (
                         plan (feet), plan (cargo (session.boat ())), period)) <
                         1.05f * u::m;
      }

      bool
      at_table (const Boatyard& yard, position_t feet, plan_extent_t period) {
        if (!yard.workshop)
          return false;
        const auto p = yard.waterline ().local (feet, period);
        const auto& bay = *yard.workshop;
        return abs (z_of (p) - bay.bench_z) <= .96f * u::m &&
               abs (x_of (p) - bay.bench.x) <= 1.38f * u::m &&
               abs (y_of (p) - bay.bench.top + .865f * u::m) < .48f * u::m;
      }

      std::optional<Verb> action (const GameSession& session,
                                  const Surroundings& here) {
        const auto& board = session.logic ().m_shore_repair;
        if (board.place == Place::absent || board.place == Place::fastened ||
            board.age < WalkerPose::pick_time || !here.places || !here.pier ||
            !here.pier->fitted || !here.pier->fitted->missing_end () ||
            !free_hands (session))
          return std::nullopt;
        const auto feet = session.walker ().position ();
        const auto period = here.places->period;
        const auto& yard = here.places->boatyard;
        if (yard && at_table (*yard, feet, period)) {
          if (board.place == Place::bench)
            return Verb::lift_plank;
          if (board.place == Place::carried)
            return Verb::return_plank;
        }
        if (yard && can_transfer (session, yard->jetty, period)) {
          if (board.place == Place::carried)
            return Verb::load_plank;
          if (board.place == Place::aboard)
            return Verb::unload_plank;
        }
        const auto p = on_deck (*here.pier, feet, period);
        if (!p)
          return std::nullopt;
        if (board.place == Place::aboard &&
            can_transfer (session, *here.pier, period))
          return Verb::unload_plank;
        if (board.place == Place::loose &&
            abs (z_of (*p) - board.station) <= 1.15f * u::m)
          return Verb::lift_plank;
        if (board.place != Place::carried)
          return std::nullopt;
        if (here.pier->length - z_of (*p) <= 1.05f * u::m)
          return Verb::mend_pier;
        return Verb::lower_plank;
      }
    }

    std::optional<position_t> landing (const mov::Boat& boat,
                                       const Surroundings& here) {
      if (!here.places)
        return std::nullopt;
      const auto period = here.places->period;
      if (const auto& yard = here.places->boatyard)
        if (auto step = alongside (boat, yard->jetty, period))
          return step;
      return here.pier ? alongside (boat, *here.pier, period) : std::nullopt;
    }

    bool offer (Affordances& list,
                const GameSession& session,
                const Surroundings& here) {
      if (auto verb = action (session, here)) {
        list.offer ({ .verb = *verb, .button = Button::use });
        return true;
      }
      const auto& board = session.logic ().m_shore_repair;
      return board.place == Place::carried ||
             (board.place != Place::absent &&
              board.age < WalkerPose::pick_time);
    }

    void perform (GameSession& session,
                  const Surroundings& here,
                  const Affordance& a) {
      if (action (session, here) != a.verb)
        return;
      auto& board = session.logic ().m_shore_repair;
      board.stature = session.logic ().m_customization.avatar.scale ();
      board.last_top.reset ();
      if (a.verb == Verb::lift_plank || a.verb == Verb::unload_plank) {
        board.from = board.place;
        board.place = Place::carried;
      } else if (a.verb == Verb::load_plank) {
        board.place = Place::aboard;
      } else if (a.verb == Verb::return_plank) {
        board.place = Place::bench;
      } else if (a.verb == Verb::mend_pier) {
        const auto& fit = *here.pier->fitted;
        board.station = fit.length - fit.pitch () / 2;
        board.place = Place::fastened;
      } else {
        board.place = Place::loose;
      }
      board.age = {};
    }

    void step (GameSession& session, const Surroundings& here, seconds_t dt) {
      auto& board = session.logic ().m_shore_repair;
      if (board.place == Place::absent)
        return;
      check_way (session, here, dt);
      board.age = std::min (board.age + dt, WalkerPose::pick_time);
      if (board.place != Place::carried)
        return;
      board.stature = session.logic ().m_customization.avatar.scale ();
      // Remember the last support while carrying. An interrupted lift
      // must never create a spare across the lake or drop one in it.
      const mov::MoverScene scene (here.trunks, session.physics ().id ());
      if (free_hands (session) && here.places && here.pier &&
          here.pier->fitted &&
          carry_clear (
            board, walker_pose (session.walker (), {}), scene, here)) {
        const auto feet = session.walker ().position ();
        const auto period = here.places->period;
        if (const auto p = on_deck (*here.pier, feet, period)) {
          if (board.age == WalkerPose::pick_time) {
            const auto& fit = *here.pier->fitted;
            board.from = Place::loose;
            board.station = std::clamp (z_of (*p) + .47f * u::m,
                                        fit.pitch () / 2,
                                        fit.floor_length () - fit.pitch () / 2);
          }
          return;
        }
        if (const auto& yard = here.places->boatyard;
            yard && board.from != Place::loose) {
          const auto& j = yard->jetty;
          const auto p = yard->waterline ().local (feet, period);
          if (on_deck (j, feet, period) ||
              (z_of (p) < .64f * u::m && length (plan (p)) < 22.f * u::m))
            return;
        }
      }
      board.place = board.from;
      board.age = WalkerPose::pick_time;
    }

    void sync (mov::TrunkField& obstacles,
               std::uint64_t key,
               const Jetty& pier,
               const ShoreRepair& state,
               std::optional<ShoreRepair::Rest>& published) {
      const auto rest = state.resting ();
      if (rest == published)
        return;
      if (rest && pier.fitted && pier.fitted->missing_end ()) {
        const auto& fit = *pier.fitted;
        const auto half = fit.plank / 2;
        const auto origin = SiteFrame { pier.root, pier.out };
        const mov::SolidBox plank {
          .center = origin.world (
            displacement ({}, rest->fastened ? -half : half, rest->station)),
          .x_axis = origin.across (),
          .z_axis = pier.out,
          .half_extents =
            spatial_extent_in_metres (Vec3 (meters_value (fit.half_width),
                                            meters_value (half),
                                            meters_value (fit.pitch () / 2))),
          .walkable_floor = true,
        };
        obstacles.set_tile_boxes (key, { &plank, 1 });
      } else {
        obstacles.set_tile_boxes (key, {});
      }
      published = rest;
    }
  }
}
