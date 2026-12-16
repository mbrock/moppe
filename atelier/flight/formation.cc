#include <atelier/flight/formation.hh>
#include <atelier/flight/reactor.hh>
#include <atelier/flight/relief.hh>

#include <moppe/runtime/process.hh>
#include <nxtrt/blocking.hpp>
#include <nxtrt/game.hpp>
#include <nxtrt/inbox.hpp>

#include <algorithm>
#include <bit>
#include <mutex>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace moppe::flight {
  namespace {
    using Report = std::variant<Plate, World>;
    using Point = nxtrt::sync_spec<Report>;
    using Rule = nxtrt::bthread<Report>;

    bool final_world (const Report& event) {
      return std::holds_alternative<World> (event);
    }

    std::size_t sample_count (const Recipe& recipe, bool preview) {
      const auto n = recipe.resolution;
      if (n < 128 || n > 4096 ||
          !std::has_single_bit (static_cast<unsigned> (n)))
        throw std::invalid_argument (
          "Use a power of two from 128 to 4096 for terrain resolution");
      const auto side = preview ? recipe.preview_side () : 1;
      return Rasters::capacity () * side * side;
    }
  }

  struct Formation::Run {
    Recipe recipe;
    bool preview;
    int extra;
    std::vector<terrain::SurfaceElevation> backing;
    Rasters rasters;
    std::vector<Rasters::loan> held;
    std::vector<Relief> views;
    World world;

    // Only the queue and the borrowed storage cross the thread boundary.
    // Only the host delivers a plate to the deck.
    std::mutex mutex;
    std::vector<Plate> pending;
    nxtrt::inbox<Report> plates;
    nxtrt::blocking_pool workers;
    Reactor reactor;
    runtime::Process process;

    Run (Recipe r, bool show, int inspect)
        : recipe (r), preview (show), extra (inspect),
          backing (sample_count (r, show)), rasters (backing),
          workers (show ? 2 : 1, 2),
          process (reactor, [this] { return play (); }) {
      held.reserve (rasters.capacity ());
      views.reserve (rasters.capacity ());
      process.require_running ();
    }

    nxtrt::task<Report> survey () {
      const auto stop = nxtrt::current_task_stop_token ();
      co_return co_await workers.run (
        [this, stop] { return sketch (recipe, rasters, stop); });
    }

    nxtrt::task<Report> generate () {
      const auto stop = nxtrt::current_task_stop_token ();
      co_return co_await workers.run ([this, stop] {
        std::function<void (Plate)> offer;
        if (preview)
          offer = [this] (Plate plate) {
            std::lock_guard lock (mutex);
            pending.push_back (std::move (plate));
          };
        return raise_land (recipe, stop, rasters, extra, offer);
      });
    }

    void keep (Report report) {
      auto plate = std::get<Plate> (std::move (report));
      held.push_back (std::move (plate.samples));
      // A late survey goes at the beginning, never over a newer surface.
      const auto at =
        std::ranges::lower_bound (views, plate.step, {}, &Relief::step);
      views.insert (at, { plate.step, plate.total, held.back ().view () });
    }

    Rule first_map () {
      keep (co_yield Point { .halt = final_world, .exec = survey () });
    }

    Rule snapshots () {
      // The final surface can finish in the same poll as several maps.
      // Keep that completion posted until the last map has been elected.
      for (;;) {
        auto event =
          co_yield Point { .halt = final_world, .exec = plates.receive () };
        const auto& plate = std::get<Plate> (event);
        const bool last = plate.step == plate.total;
        keep (std::move (event));
        if (last)
          co_return;
      }
    }

    Rule publish () {
      auto done = co_yield Point { .exec = generate () };
      world = std::get<World> (std::move (done));
    }

    nxtrt::task<void> play () {
      nxtrt::game<Report> game;
      if (preview) {
        game.add (first_map ());
        game.add (snapshots ());
      }
      game.add (publish ());
      return game.run ();
    }

    void poll () {
      if (world)
        return;
      // Never hold the worker's mutex during a turn. A stalled host
      // may have a whole batch to deliver alongside the finished world.
      std::vector<Plate> batch;
      {
        std::lock_guard lock (mutex);
        batch.swap (pending);
      }
      const auto turn = [this] {
        if (!process.pump () && !world)
          throw std::logic_error ("Terrain generation lost its result");
      };
      if (batch.empty ())
        turn ();
      for (auto& plate : batch) {
        if (!plates.try_send (std::move (plate)))
          throw std::logic_error ("Unconsumed survey plate");
        turn ();
      }
    }
  };

  Formation::Formation (Recipe recipe, bool preview, int extra)
      : m_run (std::make_unique<Run> (recipe, preview, extra)) {}

  Formation::~Formation () = default;

  void Formation::poll () {
    m_run->poll ();
  }

  std::span<const Relief> Formation::history () const {
    return m_run->views;
  }

  World Formation::result () const {
    return m_run->world;
  }
}
