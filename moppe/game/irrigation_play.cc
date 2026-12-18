#include <moppe/game/irrigation_play.hh>

#include <moppe/game/affordances.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::irrigation_play {
  namespace {
    using irrigation::Control;
    using A = irrigation::Action;
    constexpr auto m = u::m;
    constexpr auto litre = .001f * m * m * m;
    constexpr auto soak = .14f * litre;
    constexpr unsigned trigger = 0xff;

    bool access (const RigaPlay& play) {
      const auto& door = play.yard.doors[yard::store];
      return door.open && door.travel > .82f * proportion[one];
    }

    // One stable token per fitting and verb. Old clicks cannot close
    // a tap someone just opened or connect to a different post.
    unsigned token (Control c) {
      return static_cast<unsigned> (c.action) * 4 + c.tap;
    }

    Control decode (unsigned id) {
      return { static_cast<A> (id / 4), id % 4 };
    }

    Affordance visit (unsigned object, Button button) {
      return { .verb = Affordance::Verb::visit_riga,
               .button = button,
               .object = object,
               .activity = RigaAction::irrigate };
    }

    Affordance action (const Irrigation& p, Control c) {
      auto button = Button::use;
      switch (c.action) {
      case A::disconnect:
      case A::lower_lid:
      case A::wash:
        button = Button::hammock;
        break;
      case A::put_down:
      case A::drain:
      case A::plug:
        button = Button::fire;
        break;
      case A::tap_on:
      case A::tap_off:
        if (p.carrying ())
          button = Button::mount;
        break;
      default:
        if (p.armed ())
          button = Button::mount;
        break;
      }
      return visit (token (c), button);
    }

    bool
    in_soil (const RigaFrame& bed, plan_position_t at, plan_extent_t period) {
      const auto q = bed.local (at_height (at, y_of (bed.at)), period);
      return abs (x_of (q)) < riga::tomato_half_width &&
             abs (z_of (q)) < riga::tomato_half_depth;
    }
  }

  bool bed_tap (const Affordance& a) {
    if (a.activity != RigaAction::irrigate || a.object == trigger)
      return false;
    const auto c = decode (a.object);
    return c.tap == 0 && (c.action == A::tap_on || c.action == A::tap_off);
  }

  bool offer (Affordances& list,
              const RigaPlay& play,
              const KalnaSite& k,
              position_t feet,
              plan_extent_t period) {
    if (!k.water.installed ())
      return false;
    const auto& p = play.water;
    if (p.gesture)
      return false;
    const auto here = k.water.rack.local (feet, period);
    const auto front = z_of (here) > .052f * m && z_of (here) < .879f * m;
    const auto items =
      irrigation::offers (p, k.water, feet, period, access (play) && front);
    if (items.empty ())
      return false;
    // Leave the doorway usable with a coil in hand. A connected
    // nozzle reserves the use button for the trigger.
    if (p.carrying () && items.size () == 1) {
      for (auto door : { yard::store, yard::tunnel, yard::toilet }) {
        const auto q = yard::threshold (k, door).local (feet, period);
        if (abs (x_of (q)) > (door == yard::store ? 1.37f : .91f) * m ||
            abs (y_of (q)) > .66f * m || z_of (q) < -.96f * m ||
            z_of (q) > 1.77f * m ||
            !yard::clear (k, play.yard, door, feet, period))
          continue;
        const auto open = play.yard.doors[door].open;
        list.offer (
          { .verb = Affordance::Verb::visit_riga,
            .button = p.armed () ? Button::mount : Button::use,
            .object = door,
            .activity = open ? RigaAction::close : RigaAction::open });
        break;
      }
    }
    for (auto c : items)
      if (c.action != A::put_down)
        list.offer (action (p, c));
    if (p.armed ())
      list.offer (visit (trigger, Button::use));
    if (p.carrying ())
      list.offer (action (p, { A::put_down }));
    return !list.empty ();
  }

  void targets (const RigaPlay& play,
                const KalnaSite& k,
                position_t eye,
                meters_t range,
                plan_extent_t period,
                riga::Pick pick) {
    if (!k.water.installed ())
      return;
    const auto near = [&] (position_t p) {
      return terrain::nearest_image (p, eye, period);
    };
    for (const auto& t :
         irrigation::targets (play.water, k.water, access (play))) {
      auto at = near (t.at);
      if (t.control.action == A::supply_on || t.control.action == A::supply_off)
        at = near (k.water.well.at);
      if ((at - eye).magnitude () > range + t.radius)
        continue;
      pick (at, near (t.stand), t.radius, action (play.water, t.control));
    }
  }

  void perform (RigaPlay& play,
                const KalnaSite& k,
                const Affordance& a,
                position_t feet,
                plan_extent_t period) {
    if (a.object == trigger)
      return;
    if (irrigation::perform (play.water,
                             k.water,
                             decode (a.object),
                             feet,
                             period,
                             access (play))) {
      play.trigger_ready = false;
      play.nozzle = {};
    }
  }

  std::string label (const RigaPlay& play, const Affordance& a) {
    const auto& p = play.water;
    if (a.object == trigger) {
      const auto status = irrigation::hint (p);
      if (!p.supply_open || !p.fitting || !p.tap_open[*p.fitting])
        return status;
      return (p.spraying ? "Spraying  ·  " : "Hold or drag to spray  ·  ") +
             status;
    }
    const auto c = decode (a.object);
    std::string text (irrigation::label (c));
    if ((c.action == A::tap_on || c.action == A::tap_off) && !p.supply_open)
      return text + "  ·  Main off by the street";
    if (c.tap == 2 || c.action == A::drain || c.action == A::plug)
      return text + "  ·  " +
             std::to_string (
               std::lround (scalar_value (p.water_in_tub / litre))) +
             " L";
    if (c.action == A::put_down && !p.fitting)
      return text + "  ·  Connect at the beds or workbench";
    return text;
  }

  // The neighbouring actions fit a second, smaller row. Leave
  // pressure, distance and capacity readings to the main prompt.
  std::string button_label (const RigaPlay& play, const Affordance& a) {
    if (a.object == trigger) {
      const auto& p = play.water;
      if (!p.supply_open || !p.fitting || !p.tap_open[*p.fitting])
        return {};
      return p.spraying ? "Spraying" : "Hold or drag to spray";
    }
    const auto c = decode (a.object);
    switch (c.action) {
    case A::disconnect:
      return "Disconnect";
    case A::put_down:
      return "Set down";
    case A::lower_lid:
      return "Close cover";
    case A::drain:
      return "Drain";
    case A::wash:
      return "Wash plate";
    default:
      return std::string (irrigation::label (c));
    }
  }

  meters_t soil (const KalnaSite& k,
                 plan_position_t at,
                 plan_extent_t period,
                 const map::SurfaceGeometry& surface) {
    for (unsigned i = 0; i < 2; ++i) {
      const auto& base = i ? k.second_bed : k.beds;
      const auto d = terrain::torus_offset (plan (base.at), at, period);
      if (abs (x_of (d)) > .83f * m || abs (z_of (d)) > .83f * m)
        continue;
      const auto bed = riga::tomato_bed (k, i);
      if (in_soil (bed, at, period))
        return y_of (bed.at);
    }
    // On large worlds the displayed triangle can sit a hand span
    // above the collision field. Rest the nozzle and hose on the
    // visible turf and use that same surface for aim and splashes.
    return mov::mesh_contact (surface, at).height;
  }

  void before (GameSession& s, const Surroundings& around, InputFrame& input) {
    auto& logic = s.logic ();
    auto& play = logic.m_riga;
    auto& p = play.water;
    if (!around.riga || !around.riga->kalna)
      return;
    const auto& w = around.riga->kalna->water;
    if (logic.m_doing != Doing::on_foot () || s.walker ().swimming () ||
        logic.m_camp.resting || logic.m_sand.active || logic.m_on_moon) {
      irrigation::leave (p);
      play.nozzle = {};
      play.trigger_ready = false;
      return;
    }
    if (!p.carrying () && !p.gesture)
      return;
    if (p.gesture) {
      input.drive = input.turn = {};
      input.run = false;
      input.boost = {};
    }
    if (!input.use_held)
      play.trigger_ready = true;
    const auto period =
      around.places ? around.places->period : plan_extent_t {};
    irrigation::tether (s.walker (), p, w, period);
  }

  void after (GameSession& s,
              const Surroundings& around,
              const InputFrame& input,
              seconds_t dt) {
    if (!around.riga || !around.riga->kalna || !around.surface)
      return;
    auto& logic = s.logic ();
    auto& play = logic.m_riga;
    auto& p = play.water;
    const auto& k = *around.riga->kalna;
    const auto period =
      around.places ? around.places->period : plan_extent_t {};
    const auto ground = [&] (plan_position_t at) {
      return soil (k, at, period, *around.surface);
    };
    const auto wet = [&] (position_t at, cubic_meters_t water) {
      for (unsigned i = 0; i < play.beds.size (); ++i) {
        auto& crop = play.beds[i];
        if (crop.watered)
          continue;
        const auto bed = riga::tomato_bed (k, i);
        if (!in_soil (bed, plan (at), period) ||
            abs (y_of (at) - y_of (bed.at)) > .068f * m)
          continue;
        play.soil_water[i] += water;
        if (play.soil_water[i] >= soak)
          crop.watered = true;
      }
    };
    auto held = play.nozzle;
    held.spray |= play.trigger_ready && input.use_held;
    if (!held.aim)
      held.pitch =
        (.012f - .94f * logic.m_look_pitch.numerical_value_in (u::rad)) *
        u::rad;
    irrigation::step (p,
                      k.water,
                      s.subject_position (),
                      s.walker ().heading (),
                      held,
                      dt,
                      ground,
                      wet,
                      period,
                      around.trunks);
  }
}
