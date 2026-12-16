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
    runtime::Process process;

    explicit Play (Destination trip)
        : process ([this, trip = std::move (trip)] () mutable {
            nxtrt::game<Event> game;
            game.add (watch (), 1);
            game.add (offer (std::move (trip)));
            return game.run ();
          }) {
      process.pump ();
    }

    Thread watch () {
      co_yield Point { .wait = [] (Event e) { return e != replaced; },
                       .exec = changes.receive () };
    }

    Thread offer (Destination trip) {
      auto card = question.present (std::move (trip));
      result = co_yield Point { .wait = [] (Event e) { return e == replaced; },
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
                            bool refresh) {
    if (!pin || !name) {
      withdraw ();
      return;
    }
    auto vehicle = driven_machine (mode);
    if (vehicle && machine_kind (*vehicle).medium != Medium::land)
      vehicle.reset ();
    const auto old = current ();
    if (old && old->at == *pin && old->name == *name &&
        old->vehicle == vehicle &&
        (!refresh || !vehicle ||
         length (terrain::torus_offset (old->from, here, period)) <=
           3.f * u::m))
      return;
    withdraw ();
    Destination trip { *pin, here, *name, vehicle, {} };
    if (vehicle)
      trip.plan = plan_drive (graph, roads, period, here, *pin, *name);
    m_play = std::make_unique<Play> (std::move (trip));
  }

  bool TripPlanner::reply (const RoutePreview& seen, Answer answer) {
    if (!m_play || !seen)
      return false;
    const auto event = answer == Answer::ride ? Play::start : Play::clear;
    if (event == Play::start &&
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
