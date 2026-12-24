#include "garden.hh"
#include <moppe/platform/input.hh>
#include <moppe/utf8.hh>

#include <algorithm>
#include <cmath>
#include <iostream>

namespace moppe::garden {
  void Garden::key (Key k, bool down) {
    if (m_view.riding) {
      if (!down)
        m_held.erase (k);
      else if (k == Key::Escape || k == Key::Mount)
        dismount ();
      else
        m_held.insert (k);
      return;
    }
    if (toasting ()) {
      if (down && k == Key::Escape) {
        m_christmas->finish ();
        m_reset = true;
      }
      return;
    }
    if (m_digger.mounted () && k != Key::Tab && k != Key::F5) {
      m_digger.key (k, down);
      return;
    }
    if (!down) {
      m_held.erase (k);
      return;
    }
    if (m_wheel.open () &&
        (k == Key::W || k == Key::A || k == Key::S || k == Key::D))
      cancel ();
    if (m_wheel.open ()) {
      using Arrow = shared::ActionWheel::Arrow;
      if (k == Key::Escape)
        back ();
      else if (k == Key::I || k == Key::U)
        cancel ();
      else if (k == Key::Space || k == Key::Enter)
        choose ();
      else if (k == Key::R)
        m_wheel.advance (1);
      else if (k == Key::Left || k == Key::Right)
        m_wheel.arrow (k == Key::Left ? Arrow::left : Arrow::right);
      else if (k == Key::Up || k == Key::Down)
        m_wheel.arrow (k == Key::Up ? Arrow::up : Arrow::down);
      return;
    }
    if (m_inspect.tracing)
      return trace_key (k);
    if (m_menu.visible () && !m_menu.typing ()) {
      if (k == Key::Escape)
        act (Action::layout_close);
      if (k == Key::Left || k == Key::Right)
        act (Action::layout_page, k == Key::Left ? -1 : 1);
      return;
    }
    if (m_menu.typing ()) {
      if (k == Key::Enter || k == Key::Escape)
        act (k == Key::Enter ? Action::layout_create : Action::layout_close);
      else if (k == Key::Backspace)
        utf8::pop (m_menu.input);
      return;
    }
    if (m_inspect.editing) {
      if (k == Key::Enter || k == Key::Escape)
        finish_edit (k == Key::Enter);
      else if (k == Key::Backspace)
        m_inspect.editing->backspace ();
      else if (k == Key::Shift)
        m_held.insert (k);
      else if (k == Key::Tab) {
        const auto key = m_inspect.editing->field;
        const auto& item = m_plan.items[*m_inspect.selected];
        const auto order = dimensions (item, m_inspect.position);
        const int n = int (order.size ());
        const auto which = std::ranges::find (order, key) - order.begin ();
        const bool back = m_held.contains (Key::Shift);
        if (finish_edit (true) && n)
          begin_edit (order[which == n ? (back ? n - 1 : 0)
                                       : (which + (back ? n - 1 : 1)) % n]);
      }
      return;
    }
    m_held.insert (k);
    using A = Action;
    switch (k) {
    case Key::Z:
      act (A::routes);
      break;
    case Key::U:
      act (A::water);
      break;
    case Key::Mount:
      if (m_view.on_foot ()) {
        if (ride_hit ())
          menu ();
        else if (m_digger.approaching ())
          cancel ();
        else if (auto h = house_action ())
          act (h->action, h->arg);
        else if (bottle_hit () || fixture () ||
                 (bed_here () && !m_view.editing_site))
          menu ();
        else if (auto t = m_person.nearby ())
          act (A::use_fixture, t->id ());
        else if (m_digger.available (m_view, m_inspect, m_person) &&
                 m_digger.nearby (m_person))
          act (A::digger);
        else
          say ("Point at a bed, door or fitting and press F");
      }
      break;
    case Key::X:
      if (m_view.on_foot () && m_person.water ().carrying ())
        m_person.put_down ();
      break;
    case Key::One:
      act (A::plan);
      break;
    case Key::Two:
      act (A::orbit);
      break;
    case Key::Three:
      act (A::walk);
      break;
    case Key::Four:
      act (A::district);
      break;
    case Key::Five:
      act (A::scan);
      break;
    case Key::Six:
      act (A::garden);
      break;
    case Key::J:
      act (m_held.contains (Key::Shift) ? A::layout_swap
           : m_view.on_foot ()          ? A::plan
                                        : A::garden);
      break;
    case Key::Seven:
      act (A::avatar, int ((m_view.avatar + 1) % looks.size ()));
      break;
    case Key::Escape:
      if (m_view.calendar)
        act (A::calendar);
      else if (m_view.sun_card)
        act (A::garden);
      else if (m_digger.approaching ())
        cancel ();
      else if (m_view.help)
        m_view.help = false;
      else if (m_inspect.selection && m_inspect.selection->motion ())
        select_action (A::stop_moving);
      else if (m_view.mode == Mode::scan)
        act (A::orbit);
      else if (!m_view.hud)
        m_view.hud = true;
      else if (m_view.water && !m_inspect.menu && !m_person.busy ())
        m_view.water = false;
      else
        cancel ();
      break;
    case Key::Left:
    case Key::Right:
      m_view.playing = false;
      clock (m_view.hour + (k == Key::Left ? -1 : 1) *
                             (m_held.contains (Key::Shift) ? 1.f : .25f) *
                             si::hour);
      break;
    case Key::Up:
    case Key::Down: {
      act (A::step_day,
           (k == Key::Up ? 1 : -1) * (m_held.contains (Key::Shift) ? 30 : 1));
      break;
    }
    case Key::Space:
      act (A::run_clock);
      break;
    case Key::Tab:
      m_view.hud = !m_view.hud;
      break;
    case Key::T:
      act (A::trees);
      break;
    case Key::B:
      act (A::choose_tool, int (Kind::bed));
      break;
    case Key::L:
      act (m_held.contains (Key::Shift) ? A::layouts : A::foliage);
      break;
    case Key::G:
      act (A::grid);
      break;
    case Key::H:
      act (m_held.contains (Key::Shift) ? A::difference : A::heat);
      break;
    case Key::E:
      act (m_inspect.ruling () ? A::save_section : A::export_csv);
      break;
    case Key::C:
      act (m_held.contains (Key::Shift) ? A::mature_crops : A::cut);
      break;
    case Key::N:
      act (A::labels);
      break;
    case Key::M:
      act (A::measure);
      break;
    case Key::I:
      if (m_view.on_foot () && !m_held.contains (Key::Shift))
        pack ();
      else
        act (A::help);
      break;
    case Key::R:
      if (m_inspect.selection)
        select_action (A::turn_selection,
                       m_held.contains (Key::Shift) ? 5 : 90);
      else if (m_inspect.placing) {
        auto& item = *m_inspect.placing;
        if (!item.round ())
          item.angle += (m_held.contains (Key::Shift) ? 5.f : 90.f) * u::deg;
        hover ();
      } else if (m_inspect.selected) {
        const auto& p = m_plan.items[*m_inspect.selected];
        if (!p.round () && !p.existing) {
          auto next = p;
          nudge (next, Field::turn, m_held.contains (Key::Shift) ? 1 : 18);
          change_item (std::move (next));
        }
      } else
        act (A::centre);
      break;
    case Key::Enter:
      act (m_inspect.arrangement ? A::arrange_apply : A::focus);
      break;
    case Key::Screenshot:
      act (A::photos);
      break;
    case Key::F5:
      act (A::save_picture);
      break;
    case Key::Backspace:
      act (m_inspect.arrangement ? A::arrange_back : A::remove);
      break;
    case Key::Q:
      act (A::back);
      break;
    case Key::Y:
      act (A::forward);
      break;
    default:
      break;
    }
  }

  void Garden::text_input (const char* utf8) {
    if (m_menu.typing ())
      utf8::append_line (m_menu.input, utf8, 48);
    else if (m_inspect.editing)
      m_inspect.editing->type (utf8);
  }

  void Garden::water (seconds_t dt) {
    const auto& state = m_person.water ();
    if (!m_person.supply ().installed ())
      return;
    game::irrigation::Input input;
    if (m_view.on_foot () && !m_inspect.editing && !m_inspect.menu &&
        state.armed () && !m_view.help) {
      // Short taps still walk. Holding or dragging the nozzle uses the
      // ordinary primary button and leaves a secondary drag for looking.
      const auto down =
        m_trigger && (m_dragged || m_view.elapsed - *m_trigger >= .18f * u::s);
      if (down)
        m_dragged = true;
      input.spray = down || m_held.contains (Key::Record);
      if (input.spray) {
        const auto f = camera ();
        const auto x = m_x < points_t {} ? f.width * .5f : m_x;
        const auto y = m_y < points_t {} ? f.height * .5f : m_y;
        auto ray = f.ray (x, y);
        input.pitch =
          std::asin (std::clamp (direction_value (ray)[1], -1.f, 1.f)) * u::rad;
        auto ground = m_site.pick (f.eye, ray);
        if (auto target = pick ())
          input.aim =
            moved (sensor_at (
                     m_site, m_world, *target, m_view.visibility, &m_proposals),
                   displacement ({}, -sensor_height, {}));
        else if (ground)
          input.aim = *ground;
        else {
          // Aiming above the horizon sprays into the air.
          const auto origin =
            moved (m_person.feet (), displacement ({}, 1.18f * u::m, {}));
          input.aim = moved (origin, along (ray, 7.f * u::m));
        }
      }
    }
    static const Shade empty;
    m_person.flow (
      dt, input, m_world, m_view.visibility.proposed ? m_proposals : empty);
  }

  std::optional<Chore> Garden::fixture () const {
    if (!m_person.supply ().installed () || m_person.indoors () ||
        m_view.mode == Mode::scan || m_view.mode == Mode::district ||
        (!m_view.on_foot () && !m_view.water))
      return {};
    const auto frame = camera ();
    float best = 1.f;
    std::optional<Chore> answer;
    for (const auto& task : m_person.tasks ()) {
      const auto& target = task.target;
      if (target.radius <= meters_t {})
        continue;
      auto q = frame.screen (target.at);
      if (!q)
        continue;
      const auto dist = (target.at - frame.eye).magnitude ();
      if (dist < .01f * u::m || (m_view.on_foot () && dist > 32.f * u::m))
        continue;
      const auto radius = std::clamp (points_value (frame.focal) *
                                        scalar_value (target.radius / dist),
                                      8.f,
                                      39.f);
      const auto score = std::hypot (points_value (m_x) - q->x (),
                                     points_value (m_y) - q->z ()) /
                         radius;
      if (score < best) {
        // A fitting on the opposite wall can project onto this facade.
        // Leave the fixture's own housing and handle hittable.
        if (m_view.on_foot () && m_site.interior.floor) {
          const auto hit = m_world.pick (frame.eye,
                                         direction_of (target.at - frame.eye),
                                         camera_visibility ());
          if ((hit.kind == Block::structure || hit.kind == Block::building) &&
              hit.distance + target.radius + .12f * u::m < dist)
            continue;
        }
        best = score;
        answer = task;
      }
    }
    return answer;
  }

  bool Garden::digger_hit () const {
    return m_digger.available (m_view, m_inspect, m_person) &&
           m_digger.hit (
             camera (), m_x, m_y, m_world, m_proposals, camera_visibility ());
  }

  void Garden::preview (Proposal item, int except) {
    m_inspect.conflict = m_plan.conflict (m_site, item, except);
    m_inspect.preview = std::move (item);
  }

  std::string Garden::bed_label (const Proposal& bed) const {
    auto label = bed.label.empty ()
                   ? "Raised bed · " + std::string (name (bed.crop))
                   : bed.label;
    if (auto plant = m_person.planting (bed.at); plant && m_view.on_foot ()) {
      if (plant->care () == Care::harvest)
        return "Ripe · " + label;
      if (plant->care () == Care::water)
        return "Dry · " + label;
      return "Growing " +
             std::to_string (int (plant->ripe.numerical_value_in (one) * 100)) +
             "% · " + label;
    }
    return label;
  }

  void Garden::hover () {
    m_inspect.fixture.clear ();
    if (m_inspect.tracing)
      return;
    if (m_inspect.menu) {
      m_inspect.preview.reset ();
      m_inspect.conflict = {};
      auto over = m_panel.button (m_x, m_y);
      if (over && over->action == Action::place && m_inspect.at) {
        auto item =
          Proposal::make (catalog[over->argument].kind, *m_inspect.at);
        preview (item.placed (*m_inspect.at, m_view.snap));
      }
      return;
    }
    if (m_inspect.selection) {
      if (!m_down)
        select_move ();
      return;
    }
    if (m_anchor || m_inspect.pinned || m_view.mode == Mode::scan)
      return;
    // Keep the preview still while crossing onto its own controls.
    if (m_inspect.measuring && m_inspect.start && m_view.hud &&
        m_panel.button (m_x, m_y))
      return;
    m_inspect.at.reset ();
    m_inspect.preview.reset ();
    m_inspect.conflict = {};
    const bool clear = m_x >= points_t {} && m_y >= points_t {} &&
                       (!m_view.hud || !m_panel.button (m_x, m_y));
    if (m_inspect.arrangement)
      return arrange_at (clear ? pick () : std::nullopt);
    if (!clear)
      return;
    if (!m_inspect.placing && !m_inspect.measuring) {
      if (auto ride = ride_hit ()) {
        m_inspect.fixture = *ride == Ride::car    ? "Kombi"
                            : *ride == Ride::bike ? "Cross"
                                                  : "Häst";
        return;
      }
      if (bottle_hit ()) {
        m_inspect.fixture = m_view.avatar == 3 ? "Sparkling wine · Sabre it!"
                                               : "Too high! · Ask Marcel";
        return;
      }
      if (actor_hit ()) {
        m_inspect.fixture = "Gardener";
        return;
      }
      if (auto h = house_action ()) {
        m_inspect.fixture = house_label (*h);
        return;
      }
      if (auto t = fixture ()) {
        m_inspect.fixture = name (t->station, m_person.supply ().service);
        return;
      }
    }
    if (digger_hit ())
      m_inspect.fixture = "Click to ride the digger";
    m_inspect.at = pick ();
    if (m_view.on_foot () && !m_inspect.placing && !m_inspect.measuring &&
        !m_view.editing_site && m_inspect.fixture.empty ())
      if (auto bed = bed_here ())
        m_inspect.fixture = bed_label (*bed);
    if (m_inspect.placing && m_inspect.at) {
      auto item = m_inspect.placing->placed (*m_inspect.at, m_view.snap);
      if (!m_site.ground.back ().sample (item.at)) {
        m_inspect.at.reset ();
        return;
      }
      m_inspect.at = item.at;
      preview (std::move (item));
    }
  }

  std::optional<plan_position_t> Garden::pointer_ground () const {
    const auto f = camera ();
    if (auto q = m_site.pick (f.eye, f.ray (m_x, m_y)))
      return plan (*q);
    return {};
  }

  std::optional<plan_position_t> Garden::pick () const {
    const auto f = camera ();
    const auto ray = f.ray (m_x, m_y);
    if (m_view.on_foot () && m_person.cutaway () && !m_inspect.measuring) {
      const auto& home = m_site.interior;
      const auto& floor = m_person.upstairs () ? home.loft : home.floor;
      const auto dy = direction_value (ray)[1];
      if (floor && dy < -.001f) {
        const auto d = (floor->top - y_of (f.eye)) / dy;
        const auto p = plan (moved (f.eye, along (ray, d)));
        if (d > meters_t {} && floor->area.contains (p))
          return p;
      }
      if (m_person.upstairs ())
        return {};
      return pointer_ground ();
    }
    auto ground = m_site.pick (f.eye, ray);
    if (m_inspect.measuring || (m_inspect.placing && !m_view.on_foot ()) ||
        m_view.layer == Layer::aerial || m_view.layer == Layer::drone)
      return ground ? std::optional (plan (*ground)) : std::nullopt;
    auto hit = m_world.pick (f.eye, ray, camera_visibility ());
    if (m_view.visibility.proposed) {
      const auto proposal = m_proposals.pick (f.eye, ray);
      if (proposal.kind != Block::clear &&
          (hit.kind == Block::clear || proposal.distance < hit.distance))
        hit = proposal;
    }
    if (hit.kind != Block::clear &&
        (!ground || hit.distance < (*ground - f.eye).magnitude ())) {
      // Step just inside the rim when the cursor is on the near face.
      auto q = plan (moved (f.eye, along (ray, hit.distance + .018f * u::m)));
      if (auto bed = m_world.bed_at (q, .114f * u::m))
        return bed->contains (q) ? q : plan (bed->soil);
      if (hit.kind == Block::proposal || hit.kind == Block::trunk)
        return q;
      if (m_view.on_foot () && !m_view.cutaway)
        return {};
    }
    return ground ? std::optional (plan (*ground)) : std::nullopt;
  }

  std::optional<Proposal> Garden::bed_here () const {
    if (!m_inspect.at)
      return {};
    const auto at = *m_inspect.at;
    if (auto i = m_plan.find (at);
        i && m_plan.items[*i].kind == Kind::bed &&
        (m_view.visibility.proposed || m_plan.items[*i].existing))
      return m_plan.items[*i];
    if (auto b = m_world.bed_at (at))
      return Proposal::measured (m_site, *b);
    return {};
  }

  void Garden::tend (std::optional<Crop> crop) {
    if (m_view.editing_site) {
      say ("Save the bed, then plant it in a layout.");
      return;
    }
    if (m_view.on_foot () && m_person.water ().carrying ()) {
      say ("Set down the hose with X to tend the bed");
      return;
    }
    auto bed = bed_here ();
    if (!bed)
      return;
    Proposal item = *bed;
    if (crop)
      item.crop = *crop;
    else if (m_inspect.covering)
      item.mulch = *m_inspect.covering;
    cancel ();
    if (bed->crop == item.crop && bed->mulch == item.mulch)
      return;
    show_plan (true);
    if (m_view.on_foot ()) {
      if (!m_person.place (item, true))
        say ("No clear side to reach this bed");
      else if (!crop)
        say (item.mulch.present () ? "Walking over to spread mulch"
                                   : "Removing mulch");
      else
        say (*crop == Crop::soil
               ? "Clearing the crop"
               : "Walking over to plant " + std::string (name (*crop)));
      return;
    }
    m_layouts.history ().remember (m_plan);
    m_inspect.selected = m_plan.sow (item);
    m_inspect.at = item.at;
    m_inspect.pinned = true;
    save ();
  }

  void Garden::place_here (Proposal item) {
    const auto kind = item.kind;
    if (m_view.on_foot () && m_person.water ().carrying ()) {
      say ("Set down the hose with X to plant");
      return;
    }
    if (auto reason = m_plan.conflict (m_site, item); !reason.empty ()) {
      say (std::string (reason));
      return;
    }
    show_plan (true);
    if (!m_view.on_foot ()) {
      m_layouts.history ().remember (m_plan);
      m_inspect = {};
      m_inspect.at = item.at;
      m_inspect.pinned = true;
      m_inspect.selected = int (m_plan.items.size ());
      m_plan.items.push_back (item);
      save ();
    } else if (!m_person.place (item))
      say ("No clear spot within reach");
    else {
      m_inspect = {};
      say (kind == Kind::clover ? "Walking over to sow white clover"
           : kind == Kind::meadow
             ? "Walking over to sow wildflowers"
             : "Walking over to place " + std::string (name (kind)));
    }
  }

  bool Garden::bottle_hit () const {
    if (!m_christmas || !m_view.on_foot () || !m_person.indoors () ||
        m_person.upstairs () || m_person.climbing ())
      return false;
    const auto frame = camera ();
    auto p = frame.screen (m_christmas->bottle ());
    return p && std::hypot (p->x () - points_value (m_x),
                            p->z () - points_value (m_y)) < 32.f;
  }

  void Garden::menu () {
    if (m_view.sun_card)
      return;
    cancel ();
    if (m_view.mode == Mode::scan || m_view.mode == Mode::district)
      return;
    if (!m_view.hud)
      m_view.hud = true;
    if (m_view.on_foot ()) {
      if (auto ride = ride_hit ()) {
        m_held.clear ();
        m_inspect.menu = Vec2 (points_value (m_x), points_value (m_y));
        m_inspect.pinned = true;
        const bool horse = *ride == Ride::horse;
        m_menu_tree.add (horse ? Icon::approach : Icon::steering,
                         horse                ? "Rid hästen"
                         : *ride == Ride::car ? "Kör bilen"
                                              : "Kör crossen",
                         Action::outing,
                         int (*ride),
                         horse ? "Rid" : "Kör");
        m_menu_tree.add (
          Icon::approach, "Gå fram", Action::approach_ride, int (*ride));
        return show ();
      }
      if (bottle_hit ()) {
        m_held.clear ();
        m_inspect.menu = camera ().screen (m_christmas->bottle ());
        m_inspect.pinned = true;
        const bool marcel = m_view.avatar == 3;
        m_inspect.fixture = marcel ? "Sparkling wine" : "Too high for me!";
        m_menu_tree.add (Icon::drop,
                         m_christmas->toasted ? "Encore!"
                         : marcel             ? "Sabre it!"
                                              : "Ask Marcel",
                         Action::sabrage);
        return show ();
      }
      if (actor_hit ())
        return pack ();
      m_held.clear ();
      m_inspect.at = pick ();
      m_inspect.menu = Vec2 (points_value (m_x), points_value (m_y));
      m_inspect.pinned = true;
      m_menu_tree = ground_choices ();
      return show ();
    }
    if (fixture ()) {
      m_view.water = true;
      return;
    }
    hover ();
    if (!m_inspect.at) {
      say ("Right-click a point on the ground");
      return;
    }
    m_inspect.menu = Vec2 (points_value (m_x), points_value (m_y));
    m_inspect.pinned = true;
  }

  void Garden::click () {
    if (m_view.sun_card) {
      m_inspect.at = pointer_ground ();
      m_inspect.pinned = m_inspect.at.has_value ();
      return;
    }
    if (!m_inspect.menu && !m_inspect.placing && !m_inspect.ruling () &&
        ride_hit ())
      return menu ();
    if (m_view.mode == Mode::scan)
      return;
    if (m_inspect.menu) {
      cancel ();
      return;
    }
    const game::PointTap tap { m_view.elapsed, m_x, m_y };
    if (m_view.on_foot () && !m_inspect.placing && !m_inspect.ruling () &&
        m_walk_tap.repeated (tap, platform::touch_controls ()) &&
        m_person.hurry ()) {
      m_walk_tap.time = tap.time;
      return;
    }
    if (m_inspect.studying) {
      if (!m_view.on_foot ()) {
        if (auto q = pick ()) {
          m_inspect.at = q;
          m_inspect.light.reset ();
        }
        return;
      }
      cancel ();
    }
    if (!m_inspect.placing && !m_inspect.measuring &&
        (m_view.on_foot () || m_view.water)) {
      if (bottle_hit ())
        return menu ();
      if (actor_hit ())
        return pack ();
      if (auto h = house_action ())
        return act (h->action, h->arg);
      if (const auto target = fixture ()) {
        if (m_view.on_foot ())
          return menu ();
        act (Action::use_fixture, target->id ());
        return;
      }
      if (digger_hit ())
        return act (Action::digger);
    }
    m_inspect.pinned = false;
    hover ();
    if (!m_inspect.at)
      return;
    auto here = *m_inspect.at;
    if (m_inspect.measuring) {
      if (!m_inspect.start)
        m_inspect.start = here;
      else if (length (here - *m_inspect.start) >= .01f * u::m) {
        m_inspect.measuring = false;
        m_inspect.pinned = true;
      }
      return;
    }
    m_inspect.start.reset ();
    if (m_inspect.placing) {
      if (m_inspect.arrangement)
        pin_arrangement ();
      else if (m_inspect.preview)
        place_here (*m_inspect.preview);
      return;
    }
    m_inspect.pinned = true;
    if (m_view.routes () || m_view.water)
      return;
    if (m_view.on_foot ()) {
      if (bed_here () && !m_view.editing_site)
        return menu ();
      if (auto i = m_plan.find (here);
          i && m_view.visibility.proposed && !m_plan.items[*i].walkable ())
        return menu ();
      act (Action::walk_to);
      if (m_person.goal ())
        m_walk_tap = tap;
      return;
    }
    m_inspect.selected =
      m_view.visibility.proposed ? m_plan.find (here) : std::nullopt;
    if (m_inspect.selected)
      m_inspect.at = m_plan.items[*m_inspect.selected].at;
  }

  void Garden::pointer_button (Mouse b, bool down, points_t x, points_t y) {
    if (toasting ())
      return;
    m_x = x;
    m_y = y;
    if (m_view.riding) {
      m_down = down;
      return;
    }
    if (m_wheel.open ()) {
      if (down) {
        if (b == Mouse::Primary)
          point_wheel (true);
        else
          back ();
      }
      return;
    }
    if (m_digger.mounted ()) {
      if (down) {
        if (auto hit = m_view.hud ? m_panel.button (m_x, m_y) : std::nullopt) {
          if (b == Mouse::Primary && hit->action == Action::digger)
            m_digger.leave ();
          if (b == Mouse::Primary && hit->action == Action::digger_lever)
            m_digger.lever (game::SandLever (hit->argument));
          return;
        }
        m_digger.pointer (camera (), m_x, m_y);
      }
      return m_digger.button (b, down);
    }
    if (down) {
      if (m_anchor)
        cancel ();
      if (!finish_edit (true))
        return;
      m_down = true;
      m_secondary = b != Mouse::Primary;
      m_dragged = false;
      m_x0 = m_x;
      m_y0 = m_y;
      m_button = m_view.hud ? m_panel.button (m_x, m_y) : std::nullopt;
      m_inspect.grip = Grip::move;
      const bool add = !m_secondary && m_view.mode == Mode::plan &&
                       m_held.contains (Key::Shift) && !m_inspect.ruling () &&
                       !m_inspect.placing && !m_inspect.menu &&
                       !m_inspect.studying && !m_view.water &&
                       !m_view.routes ();
      if (add && m_button && m_button->action == Action::grip)
        m_button.reset ();
      if (m_button && m_button->action == Action::grip && !m_secondary &&
          m_inspect.selected && m_view.mode == Mode::plan) {
        if (auto q = pointer_ground ()) {
          m_inspect.grip = Grip (m_button->argument);
          m_anchor = *q;
          m_button.reset ();
        }
        return;
      }
      if (m_button) {
        act (m_button->action,
             m_button->argument,
             m_button->area.horizontal_fraction (m_x));
        return;
      }
      if (m_view.sun_card)
        return;
      if (m_inspect.tracing) {
        if (!m_secondary)
          trace_down ();
        return;
      }
      if (add && !m_inspect.selection)
        select_action (Action::select);
      if (!m_secondary && m_inspect.selection)
        return select_down ();
      if (m_view.on_foot () && !m_secondary && m_person.water ().armed () &&
          !m_inspect.measuring && !m_inspect.menu && !m_inspect.placing) {
        m_trigger = m_view.elapsed;
        return;
      }
      if (!m_secondary && m_inspect.placing && m_view.mode == Mode::plan) {
        m_anchor = pick ();
        return;
      }
      if (!m_secondary && !m_view.on_foot () && m_view.visibility.proposed &&
          !m_view.routes () && !m_view.water && m_view.mode != Mode::scan &&
          !m_inspect.placing && !m_inspect.ruling () && !m_inspect.menu &&
          !m_inspect.studying) {
        if (auto q = pointer_ground ()) {
          auto at = pick ();
          auto hit = at ? m_plan.find (*at) : std::nullopt;
          if (hit && !m_plan.items[*hit].existing) {
            m_anchor = *q;
            m_inspect.selected = *hit;
            m_inspect.at = m_plan.items[*hit].at;
            m_inspect.pinned = true;
          }
        }
      }
    } else if (m_down) {
      m_trigger.reset ();
      if (!m_button && m_inspect.tracing) {
        if (!m_secondary)
          trace_up ();
      } else if (!m_button && !m_secondary && m_inspect.selection)
        select_up ();
      else if (m_dragged && m_anchor && m_inspect.placing) {
        if (m_inspect.arrangement)
          pin_arrangement ();
        else if (m_inspect.preview)
          place_here (*m_inspect.preview);
        else
          say ("Choose a spot on the ground");
      } else if (m_dragged && m_anchor && m_inspect.selected) {
        if (m_inspect.preview && m_inspect.conflict.empty ())
          change_item (*m_inspect.preview);
        else if (!m_inspect.conflict.empty ())
          say (std::string (m_inspect.conflict));
        m_inspect.at = m_plan.items[*m_inspect.selected].at;
        m_inspect.preview.reset ();
        m_inspect.conflict = {};
      } else if (!m_button && !m_dragged && m_inspect.grip == Grip::move) {
        m_anchor.reset ();
        if (b == Mouse::Secondary)
          menu ();
        else if (m_secondary)
          act (Action::centre);
        else
          click ();
      }
      m_anchor.reset ();
      m_inspect.grip = Grip::move;
      m_button.reset ();
      m_down = false;
    }
  }

  void Garden::pointer_move (points_t x, points_t y, points_t dx, points_t dy) {
    if (toasting ())
      return;
    if (m_down && dx == points_t {} && dy == points_t {}) {
      dx = x - m_x;
      dy = y - m_y;
    }
    m_x = x;
    m_y = y;
    if (m_view.riding) {
      if (m_down || platform::touch_controls ()) {
        m_look_idle = {};
        m_orbit += points_value (dx) * .25f * u::deg;
        m_view.pitch =
          std::clamp (m_view.pitch - points_value (dy) * .19f * u::deg,
                      -70.f * u::deg,
                      -5.f * u::deg);
      }
      return;
    }
    if (m_wheel.open ())
      return point_wheel (false);
    if (m_digger.mounted ()) {
      if (!m_view.hud || !m_panel.button (m_x, m_y))
        m_digger.pointer (camera (), m_x, m_y);
      return;
    }
    if (m_down && m_button) {
      auto type = m_button->action;
      if (type == Action::date || type == Action::time ||
          type == Action::study_time || type == Action::sample_section)
        act (
          type, m_button->argument, m_button->area.horizontal_fraction (m_x));
      return;
    }
    if (m_down &&
        (m_dragged || std::hypot (points_value (m_x - m_x0),
                                  points_value (m_y - m_y0)) >= 3.f)) {
      m_dragged = true;
      if (m_trigger)
        return;
      if (m_inspect.tracing && !m_secondary)
        return trace_move ();
      if (m_inspect.selection && !m_secondary)
        return select_move ();
      const auto frame = camera ();
      if (m_anchor && (m_inspect.selected || m_inspect.placing)) {
        auto q = m_site.pick (frame.eye, frame.ray (m_x, m_y));
        const auto over = m_view.hud ? m_panel.button (m_x, m_y) : std::nullopt;
        if (!q || (over && over->action != Action::grip)) {
          if (m_inspect.arrangement)
            arrange_at ();
          m_inspect.preview.reset ();
          m_inspect.conflict = "Release on the ground to place";
        } else if (auto& a = m_inspect.arrangement) {
          if (a->points ().empty ()) {
            arrange_at (m_anchor);
            if (!a->pin ())
              return;
          }
          arrange_at (plan (*q));
        } else if (m_inspect.placing) {
          auto item =
            m_inspect.placing->stretched (*m_anchor, plan (*q), m_view.snap);
          m_inspect.at = item.at;
          preview (std::move (item));
        } else {
          const auto i = *m_inspect.selected;
          const auto& item = m_plan.items[i];
          preview (
            dragged (item, m_inspect.grip, *m_anchor, plan (*q), m_view.snap),
            i);
        }
      } else if (m_view.mode == Mode::orbit && !m_secondary &&
                 m_held.contains (Key::Shift)) {
        const auto scale = std::clamp (m_view.distance / frame.focal,
                                       .008f * u::m / u::pt,
                                       .044f * u::m / u::pt);
        m_view.lift (-dy * scale);
      } else if (m_view.mode == Mode::plan ||
                 (m_secondary && !m_view.on_foot ())) {
        auto scale = m_view.distance / frame.focal;
        m_view.pan (m_site, -dx * scale, dy * scale);
      } else {
        if (m_inspect.menu)
          cancel ();
        m_view.look (dx, dy);
      }
    }
    hover ();
  }

  void
  Garden::pointer_scroll (points_t x, points_t y, platform::wheel_travel_t d) {
    if (toasting () || m_view.riding)
      return;
    m_x = x;
    m_y = y;
    if (m_menu.visible ())
      return;
    if (m_wheel.open ())
      return m_wheel.advance (d > platform::wheel_travel_t {} ? 1 : -1);
    if (m_digger.mounted ())
      return m_digger.scroll (d);
    const auto factor =
      platform::wheel_zoom (d, std::exp (-.132f) * scale_factor[one]);
    if (factor == 1.f * scale_factor[one])
      return;
    auto old = camera ();
    m_view.zoom (factor);
    if (m_view.mode == Mode::plan) {
      auto current = camera ();
      auto a = m_site.pick (old.eye, old.ray (m_x, m_y));
      auto b = m_site.pick (current.eye, current.ray (m_x, m_y));
      if (a && b)
        m_view.pan (m_site, x_of (*a) - x_of (*b), z_of (*b) - z_of (*a));
    }
    hover ();
  }
}
