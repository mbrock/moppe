#include <moppe/game/shore_repair.hh>

#include <moppe/carpentry/brygga.hh>
#include <moppe/game/affordances.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/shared/walker_pose.hh>

#include <algorithm>

namespace moppe::game {
  bool ShoreRepair::deliver (const Jetty& pier) {
    if (place != Place::absent || !pier.fitted || !pier.fitted->missing_end ())
      return false;
    place = Place::loose;
    station = .49f * u::m;
    age = WalkerPose::pick_time;
    return true;
  }

  std::optional<ShoreRepair::Rest> ShoreRepair::resting () const {
    // At the bottom of the stoop the hands meet the board. Until then
    // it stays on the deck when lifting, in the hands when lowering.
    if (place == Place::absent)
      return std::nullopt;
    const bool held = place == Place::carried ? age >= touch : age < touch;
    if (held)
      return std::nullopt;
    return Rest { station, place == Place::fastened };
  }

  namespace repair {
    namespace {
      using Place = ShoreRepair::Place;
      using Verb = Affordance::Verb;

      std::optional<displacement_t> within_reach (const GameSession& session,
                                                  const Surroundings& here) {
        const auto& logic = session.logic ();
        if (!here.pier || !here.places || !here.pier->fitted ||
            !here.pier->fitted->missing_end () ||
            logic.m_doing != Doing::on_foot () || logic.m_camp.resting ||
            session.walker ().swimming () || logic.m_fire_hose ||
            session.carry.load != Load::none || session.carry.carried_by ||
            session.hauling () || line_out (logic.m_fishing.line))
          return std::nullopt;
        const auto& j = *here.pier;
        const auto p = SiteFrame { j.root, j.out }.local (
          session.walker ().position (), here.places->period);
        if (abs (y_of (p)) > .48f * u::m ||
            abs (x_of (p)) > j.half_width + .08f * u::m ||
            z_of (p) < -.63f * u::m || z_of (p) > j.length)
          return std::nullopt;
        return p;
      }

      std::optional<Verb> action (const GameSession& session,
                                  const Surroundings& here) {
        const auto& board = session.logic ().m_shore_repair;
        if (board.place == Place::absent || board.place == Place::fastened ||
            board.age < WalkerPose::pick_time)
          return std::nullopt;
        const auto p = within_reach (session, here);
        if (!p)
          return std::nullopt;
        if (board.place == Place::loose) {
          if (abs (z_of (*p) - board.station) <= 1.15f * u::m)
            return Verb::lift_plank;
          return std::nullopt;
        }
        if (here.pier->length - z_of (*p) <= 1.05f * u::m)
          return Verb::mend_pier;
        return Verb::lower_plank;
      }
    }

    bool offer (Affordances& list,
                const GameSession& session,
                const Surroundings& here) {
      if (auto verb = action (session, here)) {
        list.offer ({ .verb = *verb, .button = Button::use });
        return true;
      }
      const auto& board = session.logic ().m_shore_repair;
      return board.place != Place::absent && board.age < WalkerPose::pick_time;
    }

    void perform (GameSession& session,
                  const Surroundings& here,
                  const Affordance& a) {
      if (action (session, here) != a.verb)
        return;
      auto& board = session.logic ().m_shore_repair;
      if (a.verb == Verb::lift_plank) {
        board.place = Place::carried;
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
      board.age = std::min (board.age + dt, WalkerPose::pick_time);
      if (board.place != Place::carried)
        return;
      // Remember the last place we could have put it down. If the
      // walker dives or takes a machine, the wood stays on the pier.
      if (const auto p = within_reach (session, here)) {
        if (board.age == WalkerPose::pick_time) {
          const auto& fit = *here.pier->fitted;
          board.station = std::clamp (z_of (*p) + .47f * u::m,
                                      fit.pitch () / 2,
                                      fit.floor_length () - fit.pitch () / 2);
        }
      } else {
        board.place = Place::loose;
        board.age = WalkerPose::pick_time;
      }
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
