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

  void Garden::pack () {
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
    m_menu_tree = pack_choices ();
    show ();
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

  GardenWheel Garden::planting_tools (Collection group) const {
    GardenWheel menu;
    for (auto k : tools (group)) {
      if ((m_view.editing_site && !site_feature (k)) ||
          (k == Kind::post && !m_site.accepts_posts ()))
        continue;
      menu.add (icon_for (k), name (k), A::place, int (k));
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
      if (auto plant = m_person.planting (bed.at)) {
        if (plant->care () == Care::water)
          menu.add (Icon::drop, "Water", A::water_bed).bed = bed.at;
        if (plant->care () == Care::harvest)
          menu.add (Icon::sprout, "Harvest", A::harvest).bed = bed.at;
      }
    }
    menu.add (Icon::approach, "Walk to bed", A::visit_bed, 0, "Walk").bed =
      bed.at;
    return menu;
  }

  GardenWheel Garden::pack_choices () const {
    GardenWheel menu;
    menu.add (Icon::timepiece, "Date and time", A::calendar, 0, "Date");
    if (m_view.outings) {
      if (m_person.indoors () && !m_person.upstairs ()) {
        const auto& doors = m_site.interior.doors;
        for (int i = 0; i < int (doors.size ()); ++i)
          if (doors[i].name == "Entré")
            menu.add (Icon::door, "Till uppfarten", A::driveway, i, "Gå ut");
      }
      GardenWheel sun;
      sun.add (Icon::timepiece, "Morgon", A::hour, 9, "09:00");
      sun.add (Icon::timepiece, "Mitt på dagen", A::hour, 12, "12:00");
      sun.add (Icon::timepiece, "Skymning", A::hour, 15, "15:00");
      sun.add (Icon::timepiece, "Julkväll", A::hour, 16, "16:00");
      sun.add (Icon::timepiece, "Midnatt", A::hour, 0, "00:00");
      sun.add (Icon::tree, "Soltimmar", A::sun_card);
      menu.branch (Icon::timepiece, "Sol och tid", std::move (sun), "Tid");
    }
    if (m_person.water ().carrying ())
      for (const auto& task : m_person.tasks ())
        if (task.station == Station::nozzle)
          menu.add (Icon::drop, "Set down hose", A::use_fixture, task.id ());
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
      m_inspect.fixture = name (t->station, m_person.supply ().service);
      m_inspect.menu = camera ().screen (t->target.at);
      fitting (*t);
      for (const auto& other : m_person.tasks ())
        if (other.id () != t->id () && other.station == t->station &&
            other.door == t->door)
          fitting (other);
    } else if (digger_hit ()) {
      menu.add (Icon::spade, "Ride digger", A::digger);
    } else if (m_person.indoors ()) {
      if (m_inspect.at)
        menu.add (Icon::approach, "Walk here", A::walk_to);
    } else if (m_inspect.at) {
      const auto p = *m_inspect.at;
      const auto item =
        m_view.visibility.proposed ? m_plan.find (p) : std::nullopt;
      if (auto bed = bed_here (); bed && !m_view.editing_site) {
        m_inspect.fixture = bed_label (*bed);
        menu = bed_choices (*bed);
      } else {
        if (item)
          m_inspect.fixture = name (m_plan.items[*item].kind);
        if (!item && m_site.parcel.contains (p) &&
            !m_person.water ().carrying ()) {
          menu.branch (Icon::sprout, "Grow", planting_tools (Collection::grow));
          menu.branch (
            Icon::spade, "Build", planting_tools (Collection::build));
        }
        if (!item || m_plan.items[*item].walkable ())
          menu.add (Icon::approach, "Walk here", A::walk_to);
      }
      if (item)
        menu.add (Icon::controls, "Edit in Plan", A::edit, 0, "Edit");
      menu.add (Icon::inspect, "Inspect sun", A::inspect);
      if (!item && m_inspect.fixture.empty ())
        menu.add (Icon::ladder, "Measure", A::start_ruler);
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
