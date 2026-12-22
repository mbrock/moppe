#pragma once

// A tour of Hola's garden through the normal offers: a stop at each
// kind of fixture. MOPPE_HOLA_STOP=N starts at the Nth stop, for stills.
#include <moppe/environment.hh>
#include <moppe/game/affordances.hh>
#include <moppe/game/capture_scripts.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/world_places.hh>
#include <moppe/shared/hola.hh>

#include <cstdlib>
#include <iterator>
#include <optional>
#include <stdexcept>

namespace moppe::game::riga::reel {
  // Millimetres in the plot frame, like moppe/shared/hola.hh.
  struct HolaStop {
    int x, y, z;
    // 0 faces into the plot (-Z), 1 out (+Z), 2 east, 3 west.
    int facing;
    RigaAction first;
    Button button = Button::use;
    std::optional<RigaAction> then {};
    Button then_button = Button::fire;
    // Eye and target. Without them the game frames the seat or bed.
    std::optional<std::array<int, 6>> camera {};
    int lens = 50;
    bool raised = false;
    // In the rest yurt, x, y and z are in the frame of its back bench.
    bool yurt = false;
  };

  inline RigaFrame hola_stop_frame (const RigaFrame& plot,
                                    const HolaStop& stop) {
    if (!stop.yurt)
      return plot;
    const auto room = hola::tents[2].frame (plot);
    const auto angle = 12.5f * hola::turn;
    return { room.at,
             unit_direction (
               direction_value (room.across ()) * libm::sin (angle) +
               direction_value (room.forward) * libm::cos (angle)) };
  }

  inline displacement_t hola_mm (int x, int y, int z) {
    return displacement (x * hola::mm, y * hola::mm, z * hola::mm);
  }

  inline constexpr auto hola_stop_seconds = 6.f * u::s;

  inline const HolaStop* hola_stops (std::size_t& count) {
    using A = RigaAction;
    using B = Button;
    using namespace hola;
    using C = std::array<int, 6>;
    const int pool = pools[1], seat = stool_x + 2 * stool_step;
    static const HolaStop stops[] {
      { pool,
        platform,
        -5840,
        0,
        A::cannonball,
        B::fire,
        {},
        B::fire,
        C { pool + 3300, 3100, -4900, pool, 800, -8000 },
        52,
        true },
      { showers[2],
        100,
        shower_z + 150,
        0,
        A::warm_shower,
        B::use,
        {},
        B::fire,
        C { -600, 2400, 3200, -4600, 1250, -800 },
        56 },
      { stage[0] + 900,
        100,
        stage[1] + 1250,
        0,
        A::spin,
        B::use,
        A::confetti,
        B::fire,
        C { stage[0] + 600,
            3400,
            stage[1] + 5800,
            stage[0],
            400,
            stage[1] - 1200 },
        60,
        true },
      { lantern[0],
        0,
        lantern[1] + 1150,
        0,
        A::lantern,
        B::use,
        {},
        B::fire,
        C { lantern[0] + 2400,
            2100,
            lantern[1] + 3600,
            lantern[0],
            1100,
            lantern[1] },
        48 },
      { bar[0],
        0,
        bar[1] + 1000,
        0,
        A::lemonade,
        B::fire,
        {},
        B::fire,
        C { bar[0] + 1100,
            1750,
            bar[1] + 1500,
            bar[0] + 280,
            1030,
            bar[1] + 300 },
        42 },
      { seat,
        0,
        table[1] - stool_z - 620,
        1,
        A::perch,
        B::use,
        A::dice,
        B::fire,
        C { seat + 1400,
            2000,
            table[1] + 1500,
            seat + 350,
            800,
            table[1] - 500 } },
      { loungers[1] + 860,
        0,
        lounger_z + 300,
        3,
        A::lounge,
        B::use,
        {},
        B::fire,
        C { loungers[1] + 2600,
            2000,
            lounger_z + 3000,
            loungers[1],
            700,
            lounger_z - 200 } },
      { daybeds[4],
        0,
        daybed_z + 1700,
        0,
        A::lounge,
        B::use,
        {},
        B::fire,
        C { daybeds[4] + 2400,
            2200,
            daybed_z + 3200,
            daybeds[4],
            550,
            daybed_z - 100 } },
      { clock[0],
        95,
        clock[1] + 880,
        0,
        A::stopwatch,
        B::use,
        {},
        B::fire,
        C { clock[0] + 900, 1950, clock[1] + 1700, clock[0], 2050, clock[1] },
        40 },
      { 0,
        170,
        tents[2].radius - 1450,
        0,
        A::perch,
        B::use,
        {},
        B::fire,
        {},
        50,
        true,
        true },
      { stage[0] - 1000, 0, stage[1] - 2100, 1, A::perch, B::use, A::spin },
    };
    count = std::size (stops);
    return stops;
  }

  inline std::size_t hola_first_stop () {
    const auto* text = environment ("MOPPE_HOLA_STOP");
    return text ? std::size_t (std::atoi (text)) : 0;
  }

  inline void hola_visit (const ScriptStage& s,
                          InputFrame& input,
                          seconds_t before,
                          seconds_t now,
                          auto stand,
                          auto press,
                          auto shot) {
    std::size_t count = 0;
    const auto* stops = hola_stops (count);
    const auto& plot = s.places.riga.hola->plot;
    // Marks are on the script's clock, which starts at the first stop.
    const auto first = hola_first_stop ();
    const auto i = first + std::size_t (scalar_value (now / hola_stop_seconds));
    if (i >= count)
      return;
    const auto& stop = stops[i];
    const auto start = float (i - first) * hola_stop_seconds;
    const auto tap = [&] (seconds_t mark) {
      return before < mark && now >= mark;
    };
    const auto frame = hola_stop_frame (plot, stop);
    const direction_t ways[] {
      -frame.forward, frame.forward, frame.across (), -frame.across ()
    };
    // The stand at the first stop is the script's staging.
    if (tap (start) && i > first)
      stand (s,
             frame,
             hola_mm (stop.x, stop.y, stop.z),
             ways[stop.facing],
             stop.raised);
    if (stop.camera) {
      const auto& c = *stop.camera;
      const auto eye = hola_mm (c[0], c[1], c[2]);
      shot (plot,
            start,
            hola_stop_seconds,
            eye,
            eye,
            hola_mm (c[3], c[4], c[5]),
            stop.lens * u::deg);
    }
    press (start + .35f * u::s, stop.first, stop.button);
    if (stop.then)
      press (start + 1.4f * u::s, *stop.then, stop.then_button);
    // Get up from a seat, bed or plunge before walking to the next stop.
    if (s.session.logic ().m_camp.resting)
      press (
        start + hola_stop_seconds - .4f * u::s, std::nullopt, Button::mount);
    (void)input;
  }

  inline void hola_stage (const ScriptStage& s, auto stand) {
    if (!s.places.riga.hola)
      throw std::runtime_error ("This world has no Hola Sauna");
    std::size_t count = 0;
    const auto* stops = hola_stops (count);
    const auto first = hola_first_stop ();
    if (first >= count)
      throw std::runtime_error ("MOPPE_HOLA_STOP is past the last stop");
    const auto& plot = s.places.riga.hola->plot;
    const auto& stop = stops[first];
    const auto frame = hola_stop_frame (plot, stop);
    const direction_t ways[] {
      -frame.forward, frame.forward, frame.across (), -frame.across ()
    };
    stand (s,
           frame,
           hola_mm (stop.x, stop.y, stop.z),
           ways[stop.facing],
           stop.raised);
  }
}
