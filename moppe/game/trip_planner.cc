#include <moppe/game/trip_planner.hh>

#include <moppe/runtime/process.hh>
#include <moppe/terrain/torus.hh>

#include <utility>

#include <nxtui/presentation.hpp>

namespace moppe::game {
  // The card is independent of the window showing it. Switching from
  // the corner map to the atlas, for instance, leaves the question live.
  // Losing the seat or replacing the destination withdraws both views.
  struct TripPlanner::Play {
    enum Event { start, clear, replaced };
    using Thread = nxtrt::bthread<Event>;
    using Point = nxtrt::sync_spec<Event>;
    nxtui::presentation<Destination, Event> question;
    nxtrt::inbox<Event> changes;
    std::optional<Event> result;
    // The game, one card acceptance and its inbox reader.
    nxtrt::static_deck_task_storage<3> tasks;
    runtime::Process process;

    explicit Play (Destination trip)
        : process (tasks.ref (), [this, trip = std::move (trip)] () mutable {
            nxtrt::game<Event> game;
            game.add (watch (), 1);
            game.add (offer (std::move (trip)));
            return game.run ();
          }) {
      process.pump ();
    }

    Thread watch () {
      co_yield Point { .wait = nxtrt::one_of (start, clear),
                       .input = &changes };
    }

    Thread offer (Destination trip) {
      auto card = question.present (std::move (trip));
      result = co_yield Point { .wait = nxtrt::one_of (replaced),
                                .exec = card.accept () };
    }
  };

  TripPlanner::TripPlanner () = default;
  TripPlanner::~TripPlanner () = default;

  void TripPlanner::withdraw () {
    if (m_play) {
      (void)m_play->changes.try_send (Play::replaced);
      m_play->process.pump ();
      m_play.reset ();
    }
  }

  RoutePreview TripPlanner::current () const {
    return m_play ? m_play->question.current () : nullptr;
  }

  void TripPlanner::update (const PostGraph& graph,
                            const terrain::RoadNetwork& roads,
                            plan_extent_t period,
                            plan_position_t here,
                            Doing mode,
                            const std::optional<plan_position_t>& pin,
                            const std::optional<std::string>& name,
                            bool refresh,
                            Directions::Way path,
                            const WorldGround* water) {
    if (!pin || !name) {
      withdraw ();
      return;
    }
    auto vehicle = driven_machine (mode);
    const bool afloat =
      vehicle && machine_kind (*vehicle).medium == Medium::water;
    if (vehicle && machine_kind (*vehicle).medium != Medium::land &&
        !(afloat && water))
      vehicle.reset ();
    // Offer a walk around the sign or beside the trail. Someone who
    // paused to pick berries can rejoin it from the map.
    const auto approach = vehicle == Machine::bike ? path : nullptr;
    if (mode != Doing::on_foot ())
      path.reset ();
    if (path) {
      const auto entry = path->join_trail (here, period);
      if (!entry ||
          length (terrain::torus_offset (*pin, path->place, period)) >
            .1f * u::m ||
          (entry->miss > 6.f * u::m &&
           length (terrain::torus_offset (
             here, path->line.points.front (), period)) > 24.f * u::m))
        path.reset ();
    }
    const auto old = current ();
    if (old && old->at == *pin && old->name == *name &&
        old->vehicle == vehicle && old->walk == path &&
        (!refresh || !vehicle ||
         length (terrain::torus_offset (old->from, here, period)) <=
           3.f * u::m))
      return;
    withdraw ();
    Destination trip { *pin, here, *name, vehicle, {}, std::move (path) };
    if (vehicle && afloat)
      trip.plan = plan_water (*water, here, *pin, *name);
    else if (vehicle)
      trip.plan = plan_drive (
        graph, roads, period, here, *pin, *name, false, approach.get ());
    m_play = std::make_unique<Play> (std::move (trip));
  }

  bool TripPlanner::reply (const RoutePreview& seen, Answer answer) {
    if (!m_play || !seen)
      return false;
    const auto event = answer == Answer::remove ? Play::clear : Play::start;
    if (answer == Answer::walk && !seen->walk)
      return false;
    if (answer == Answer::ride &&
        (!seen->vehicle || !seen->plan.route || !seen->plan.route->rideable ()))
      return false;
    if (!m_play->question.answer (seen, event))
      return false;
    m_play->process.pump ();
    const bool accepted = m_play->result == event;
    m_play.reset ();
    return accepted;
  }
}
