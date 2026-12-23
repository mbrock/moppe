#include "garden.hh"

namespace moppe::garden {
  namespace {
    using A = Action;

    Icon icon_for (Kind kind) {
      switch (kind) {
      case Kind::fruit:
      case Kind::broadleaf:
      case Kind::spruce:
        return Icon::tree;
      case Kind::bed:
      case Kind::compost:
      case Kind::path:
      case Kind::patio:
        return Icon::spade;
      case Kind::house:
      case Kind::shed:
        return Icon::house;
      case Kind::post:
      case Kind::fence:
        return Icon::log;
      case Kind::bench:
        return Icon::chair;
      case Kind::barrel:
        return Icon::drop;
      default:
        return Icon::sprout;
      }
    }
  }

  void Garden::draw_cursor (render::Renderer& r) {
    using Cue = game::CursorCue;
    auto cue = Cue::point;
    const auto [x, y] = *m_cursor;
    if (m_wheel.open ())
      cue = Cue::menu;
    else if (m_dragged && m_down)
      cue = Cue::drag;
    else if (!m_inspect.conflict.empty ())
      cue = Cue::blocked;
    else if (!m_inspect.fixture.empty () || m_panel.button (x, y) ||
             (!m_inspect.placing && bed_here ()))
      cue = Cue::choose;
    m_curves.clear ();
    if (m_walk_tap.time >= seconds_t {})
      game::append_tap (
        m_curves, m_walk_tap.x, m_walk_tap.y, m_view.elapsed - m_walk_tap.time);
    game::append_cursor (m_curves, x, y, cue);
    r.draw_hud_curves (m_curves);
  }

  namespace {
    position_t backpack (const Gardener& g) {
      return moved (g.feet (), displacement ({}, 1.15f * u::m, {}));
    }
  }

  bool Garden::actor_hit () const {
    if (m_view.mode != Mode::garden)
      return false;
    const auto frame = camera ();
    const auto delta = backpack (m_person) - frame.eye;
    const auto ray = frame.ray (m_x, m_y);
    const auto along_ray =
      dot (displacement_value (delta), direction_value (ray)) * u::m;
    return along_ray > meters_t {} &&
           (delta - along (ray, along_ray)).magnitude () < .37f * u::m;
  }

  void Garden::pack (bool water) {
    cancel ();
    m_view.hud = true;
    m_view.help = false;
    m_held.clear ();
    m_down = false;
    m_button.reset ();
    const auto frame = camera ();
    m_inspect.menu = frame.screen (backpack (m_person))
                       .value_or (Vec2 (points_value (frame.width) / 2,
                                        points_value (frame.height) / 2));
    m_menu_tree = water ? water_choices () : pack_choices ();
    show ();
    if (water && !m_wheel.open ())
      say (m_person.supply ().installed () ? "No water tasks available"
                                           : "Place a hose post to add water");
  }

  std::optional<Garden::Choice> Garden::house_action () const {
    if (!m_view.on_foot () ||
        (m_site.interior.doors.empty () && !m_site.interior.stairs))
      return {};
    const auto frame = camera ();
    const auto ray = frame.ray (m_x, m_y);
    if (m_person.stair_hit (frame.eye, ray))
      return Choice { A::stairs, 0 };
    if (auto door = m_person.door_hit (frame.eye, ray)) {
      if (m_person.doors ()[*door].open)
        return Choice { A::toggle_door, *door };
      return Choice { A::enter, *door };
    }
    return {};
  }

  std::string Garden::house_label (Choice c) const {
    if (c.action == A::stairs)
      return m_person.upstairs () ? "Go downstairs" : "Go upstairs";
    if (c.action == A::toggle_door)
      return "Close door";
    return (m_person.indoors () ? "Go outside · " : "Enter · ") +
           m_site.interior.doors[c.arg].name;
  }

  GardenWheel Garden::planting_tools (Collection group, Action action) const {
    GardenWheel menu;
    for (auto k : tools (group)) {
      if ((m_view.editing_site && !site_feature (k)) ||
          (k == Kind::post && !m_site.accepts_posts ()))
        continue;
      menu.add (icon_for (k), name (k), action, int (k));
    }
    return menu;
  }

  GardenWheel Garden::bed_choices (const Proposal& bed) const {
    GardenWheel menu;
    if (!m_person.water ().carrying ()) {
      GardenWheel sow, cover;
      for (int i = 1; i < int (std::size (crops)); ++i)
        if (crops[i] != bed.crop)
          sow.add (Icon::sprout, name (crops[i]), A::sow, i).bed = bed.at;
      if (bed.crop != Crop::soil)
        sow.add (Icon::spade, "Clear crop", A::sow).bed = bed.at;
      menu.branch (Icon::sprout, "Sow", std::move (sow));
      for (auto material : { Covering::straw, Covering::leaves }) {
        GardenWheel depths;
        for (int cm : mulch_depths_cm) {
          Mulch layer { material, cm * .01f * u::m };
          if (bed.mulch.material == material &&
              abs (bed.mulch.thickness - layer.thickness) < .0001f * u::m)
            continue;
          auto depth = std::to_string (cm) + " cm";
          auto& choice =
            depths.add (Icon::spade,
                        std::string (name (material)) + " " + depth,
                        A::mulch_apply,
                        0,
                        depth);
          choice.bed = bed.at;
          choice.mulch = layer;
        }
        cover.branch (Icon::spade, name (material), std::move (depths));
      }
      if (bed.mulch.present ())
        cover.add (Icon::spade, "Remove mulch", A::mulch_apply, 0, "Remove")
          .bed = bed.at;
      menu.branch (Icon::spade, "Mulch", std::move (cover));
    }
    menu.add (Icon::approach, "Walk to bed", A::visit_bed, 0, "Walk").bed =
      bed.at;
    return menu;
  }

  GardenWheel Garden::water_choices () const {
    GardenWheel menu;
    const auto tasks = m_person.tasks ();
    const auto& supply = m_person.supply ();
    for (auto station : fixtures (supply, true)) {
      GardenWheel actions;
      for (const auto& task : tasks)
        if (task.station == station) {
          auto& target = station == Station::nozzle ? menu : actions;
          target.add (task.door ? Icon::door : Icon::drop,
                      task.label (supply.service),
                      A::use_fixture,
                      task.id (),
                      panel::water_verb (task, supply.service));
        }
      menu.branch (
        Icon::drop, name (station, supply.service), std::move (actions));
    }
    return menu;
  }

  GardenWheel Garden::pack_choices () const {
    GardenWheel menu;
    const auto& home = m_site.interior;
    const bool indoors = m_person.indoors ();
    const bool carrying = m_person.water ().carrying ();
    if (indoors && home.stairs)
      menu.add (Icon::ladder, house_label ({ A::stairs, 0 }), A::stairs);
    if (!indoors) {
      if (!m_view.editing_site) {
        GardenWheel beds;
        int number = 0;
        auto add_bed = [&] (const Proposal& bed) {
          const auto title = "Bed " + std::to_string (++number);
          const auto label =
            bed.label.empty () ? name (bed.crop) : std::string_view (bed.label);
          beds.branch (Icon::sprout,
                       title + " · " + std::string (label),
                       bed_choices (bed),
                       title);
        };
        if (m_view.visibility.proposed)
          for (const auto& item : m_plan.items)
            if (item.kind == Kind::bed && !item.existing)
              add_bed (item);
        // A planting on a surveyed bed is an overlay, not a second bed.
        for (const auto& bed : m_world.beds ()) {
          auto i = m_plan.find (plan (bed.soil));
          if (i && m_plan.items[*i].existing)
            add_bed (m_plan.items[*i]);
          else
            add_bed (Proposal::measured (m_site, bed));
        }
        menu.branch (Icon::sprout, "Tend beds", std::move (beds), "Beds");
      }
      if (!carrying) {
        GardenWheel tools;
        tools.branch (Icon::sprout,
                      "Grow",
                      planting_tools (Collection::grow, A::choose_tool));
        tools.branch (Icon::spade,
                      "Build",
                      planting_tools (Collection::build, A::choose_tool));
        menu.branch (Icon::spade, "Plant or build", std::move (tools), "Plant");
      }
      menu.branch (Icon::drop, "Water & hose", water_choices (), "Water");
    }
    if (!m_person.upstairs () && !carrying) {
      GardenWheel doors;
      for (int i = 0; i < int (home.doors.size ()); ++i)
        doors.add (Icon::door, home.doors[i].name, A::enter, i);
      menu.branch (Icon::door,
                   indoors ? "Go outside" : "Go inside",
                   std::move (doors),
                   indoors ? "Outside" : "Inside");
    }
    const bool eye = m_view.mode == Mode::walk;
    menu.add (
      Icon::inspect, eye ? "Overhead" : "Eye level", eye ? A::garden : A::walk);
    GardenWheel avatars;
    for (int i = 0; i < int (looks.size ()); ++i)
      avatars.add (Icon::approach, looks[i].name, A::avatar, i);
    menu.branch (
      Icon::approach, "Change avatar", std::move (avatars), "Avatar");
    menu.add (Icon::pack, "Plan mode", A::plan, 0, "Plan");
    return menu;
  }

  GardenWheel Garden::ground_choices () {
    GardenWheel menu;
    auto fitting = [&] (const Chore& t) {
      menu.add (t.door ? Icon::door : Icon::drop,
                t.label (m_person.supply ().service),
                A::use_fixture,
                t.id (),
                panel::water_verb (t, m_person.supply ().service));
    };
    if (auto h = house_action ()) {
      if (h->action == A::stairs)
        menu.add (Icon::ladder, house_label (*h), A::stairs);
      else {
        menu.add (Icon::approach,
                  m_person.indoors () ? "Go outside" : "Go inside",
                  A::enter,
                  h->arg);
        menu.add (Icon::door,
                  m_person.doors ()[h->arg].open ? "Close" : "Open",
                  A::toggle_door,
                  h->arg);
      }
    } else if (auto t = fixture ()) {
      fitting (*t);
      for (const auto& other : m_person.tasks ())
        if (other.id () != t->id () &&
            (other.target.at - t->target.at).magnitude () < 1.f * u::m)
          fitting (other);
      menu.branch (Icon::drop, "Water & hose", water_choices (), "Water");
    } else if (digger_hit ()) {
      menu.add (Icon::spade, "Ride digger", A::digger);
    } else if (m_person.indoors ()) {
      if (m_inspect.at)
        menu.add (Icon::approach, "Walk here", A::walk_to);
      if (m_site.interior.stairs)
        menu.add (Icon::ladder, house_label ({ A::stairs, 0 }), A::stairs);
    } else if (m_inspect.at) {
      const auto p = *m_inspect.at;
      if (auto bed = bed_here (); bed && !m_view.editing_site) {
        menu = bed_choices (*bed);
      } else {
        if (m_site.parcel.contains (p) && !m_person.water ().carrying ()) {
          menu.branch (
            Icon::sprout, "Grow", planting_tools (Collection::grow, A::place));
          menu.branch (
            Icon::spade, "Build", planting_tools (Collection::build, A::place));
        }
        menu.add (Icon::approach, "Walk here", A::walk_to);
      }
      menu.branch (Icon::drop, "Water & hose", water_choices (), "Water");
      if (m_view.visibility.proposed && m_plan.find (p))
        menu.add (Icon::controls, "Edit in Plan", A::edit, 0, "Edit");
      menu.add (Icon::inspect, "Inspect sun", A::inspect);
      menu.add (Icon::ladder, "Measure", A::start_ruler);
      if (m_layouts.history ().can_undo ())
        menu.add (Icon::back, "Undo", A::back);
      if (m_layouts.history ().can_redo ())
        menu.add (Icon::controls, "Redo", A::forward);
    }
    return menu;
  }

  void Garden::show () {
    m_choices = m_menu_tree.question ();
    if (m_choices.empty ())
      return cancel ();
    m_wheel.offer (int (m_choices.size ()), m_menu_tree.focus ());
    const auto anchor = *m_inspect.menu;
    std::optional<shared::ActionWheel::Point> actor;
    if (m_view.mode == Mode::garden)
      if (auto p = camera ().screen (backpack (m_person)))
        actor = { p->x () * u::pt, p->z () * u::pt };
    m_wheel.beside (anchor.x () * u::pt, anchor.z () * u::pt, actor);
  }

  void Garden::back () {
    m_menu_tree.back ();
    show ();
  }

  void Garden::choose () {
    const auto& choice = m_choices.at (m_wheel.index ());
    const auto action = choice.action;
    const auto arg = choice.arg;
    if (action == A::close)
      return back ();
    if (action == A::none) {
      m_menu_tree.open (m_wheel.index ());
      return show ();
    }
    if (choice.bed)
      m_inspect.at = choice.bed;
    if (action == A::mulch_apply)
      m_inspect.covering = choice.mulch;
    m_wheel.close ();
    m_menu_tree = {};
    m_inspect.menu.reset ();
    act (action, arg);
  }

  void Garden::point_wheel (bool tap) {
    const auto frame = camera ();
    const auto dial = m_wheel.layout (frame.width, frame.height);
    if (m_wheel.point (dial, m_x, m_y, tap))
      choose ();
    else if (tap)
      back ();
  }
}
