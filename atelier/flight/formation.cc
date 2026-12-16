#include <atelier/flight/formation.hh>
#include <atelier/flight/reactor.hh>
#include <atelier/flight/relief.hh>

#include <nxtrt/bell.hpp>
#include <nxtrt/blocking.hpp>
#include <nxtrt/game.hpp>

#include <algorithm>
#include <bit>
#include <deque>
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
    // The host rings the bell on its own deck, never from a worker.
    std::mutex mutex;
    std::deque<Plate> pending;
    nxtrt::bell changed;
    nxtrt::blocking_pool workers;
    Reactor reactor;
    nxtrt::deck deck;
    nxtrt::root_task<void> root;

    Run (Recipe r, bool show, int inspect)
        : recipe (r), preview (show), extra (inspect),
          backing (sample_count (r, show)), rasters (backing),
          workers (show ? 2 : 1, 2), deck (&reactor),
          root (deck, [this] { return play (); }) {
      held.reserve (rasters.capacity ());
      views.reserve (rasters.capacity ());
      root.start ();
      deck.run_until_idle ();
    }

    ~Run () {
      if (!root.inner ().done ())
        reactor.stop (deck, root.inner ());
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

    nxtrt::task<Report> next_plate () {
      for (;;) {
        {
          std::lock_guard lock (mutex);
          if (!pending.empty ()) {
            auto next = std::move (pending.front ());
            pending.pop_front ();
            co_return next;
          }
        }
        co_await changed;
        changed.reset ();
      }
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
          co_yield Point { .halt = final_world, .exec = next_plate () };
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
      {
        std::lock_guard lock (mutex);
        if (!pending.empty ())
          changed.ring ();
      }
      reactor.poll (deck);
      deck.run_until_idle ();
      if (root.inner ().done ()) {
        root.inner ().result ();
        if (!world)
          throw std::logic_error ("Terrain generation lost its result");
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
