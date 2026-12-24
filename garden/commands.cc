#include "garden.hh"

#include <cmath>
#include <iostream>

namespace moppe::garden {
  void Garden::begin_edit (Field field) {
    auto& p = m_plan.items[*m_inspect.selected];
    m_inspect.editing = ItemEdit { field, value_of (p, field, false) };
    m_held.clear ();
    platform::set_text_input (true);
  }

  bool Garden::change_item (Proposal next, bool geometry) {
    const auto index = *m_inspect.selected;
    const auto& item = m_plan.items[index];
    if (item == next)
      return true;
    if (geometry) {
      if (next.kind == Kind::barrel &&
          (next.height < .1f * u::m || next.outlet > next.height * .90f)) {
        say ("The rim needs to stay above the tap");
        return false;
      }
      if (auto reason = m_plan.conflict (m_site, next, index);
          !reason.empty ()) {
        say (std::string (reason));
        return false;
      }
    }
    m_layouts.history ().remember (m_plan);
    m_inspect.at = next.at;
    m_plan.items[index] = std::move (next);
    save (geometry);
    return true;
  }

  bool Garden::finish_edit (bool accept) {
    if (!m_inspect.editing)
      return true;
    if (accept) {
      auto next = m_plan.items[*m_inspect.selected];
      auto& draft = *m_inspect.editing;
      const auto error = draft.apply (next);
      if (!error.empty ())
        say (std::string (error));
      if (!error.empty () ||
          !change_item (std::move (next), draft.field != Field::label)) {
        // Keep focus but select the rejected value for easy correction.
        draft.replace = true;
        return false;
      }
    }
    platform::set_text_input (false);
    m_inspect.editing.reset ();
    return true;
  }

  void Garden::cancel (bool keep_ruler) {
    m_view.calendar = false;
    m_boarding.reset ();
    m_to_driveway = false;
    finish_edit (false);
    m_digger.cancel_approach ();
    m_trigger.reset ();
    m_walk_tap = {};
    m_wheel.close ();
    m_menu_tree = {};
    m_choices.clear ();
    m_person.cancel ();
    m_layout_picker = {};
    if (m_inspect.tracing)
      m_picture_picker = {};
    if (m_inspect.selection || m_inspect.tracing)
      m_down = false;
    if (!keep_ruler || !m_inspect.ruling ())
      m_inspect = {};
    if (m_anchor)
      m_down = false;
    m_anchor.reset ();
  }

  void Garden::layout_action (Action action, int arg) {
    using A = Action;
    if (action == A::groups || action == A::save_group ||
        (m_menu.groups () && action != A::layout_page))
      return group_action (action, arg);
    if (m_view.editing_site && !m_menu.groups ()) {
      say ("Save the site or discard changes to return to layouts.");
      return;
    }
    using Page = LayoutMenu::Page;
    auto& menu = m_menu;
    menu.error.clear ();
    try {
      switch (action) {
      case A::projects:
        if (!m_options.projects.empty () && !m_layouts.unsaved () &&
            !m_print.valid () && !menu.typing ())
          m_change = Change::library;
        return;
      case A::layouts:
        m_view.hud = true;
        m_view.help = false;
        m_held.clear ();
        m_trigger.reset ();
        menu = {};
        menu.page = Page::list;
        menu.printing = m_print.valid ();
        menu.projects = !m_options.projects.empty ();
        menu.choices = m_layouts.list (m_site);
        for (int i = 0; i < int (menu.choices.size ()); ++i)
          if (menu.choices[i].file == m_layouts.active ()) {
            menu.first = (i / menu.page_size) * menu.page_size;
            menu.choices[i].preview = m_plan;
          }
        if (m_layouts.unsaved ())
          menu.error = "Changes are in memory. Save a copy before switching.";
        else if (m_inspect.measurement ())
          menu.notice = "PDFs include the pinned ground profile.";
        return;
      case A::layout_download: {
        const auto exports = m_site.directory.parent_path () / "exports";
        const auto file = exports / (m_layouts.title () + ".garden");
        m_plan.save (m_site, file);
        menu.notice = "Open this file on another device with the same garden.";
        return;
      }
      case A::layout_import: {
        if (menu.page != Page::list || m_layouts.unsaved ())
          return;
        if (!m_layout_picker.valid ()) {
          m_layout_picker =
            platform::choose_file ("Garden layouts", "garden", 8 * 1024 * 1024);
          return;
        }
        if (m_layout_picker.wait_for (std::chrono::seconds (0)) !=
            std::future_status::ready)
          return;
        auto file = m_layout_picker.get ();
        if (!file)
          return;
        // The example path validates the site and creates a uniquely named
        // copy. Never edit the selected file or overwrite an existing plan.
        m_plan = m_layouts.open (
          m_site, { file->path, file->name.stem ().string (), true, {} });
        break;
      }
      case A::layout_print:
        if (!m_print.valid ()) {
          menu.notice.clear ();
          menu.printing = true;
          m_print = std::async (
            MOPPE_THREADLESS ? std::launch::deferred : std::launch::async,
            [&s = m_site,
             &world = m_world,
             layout = m_plan,
             date = m_view.day,
             visible = m_view.visibility,
             title = m_layouts.title (),
             out = m_layouts.print_folder (),
             fonts = printing_fonts (),
             ruler = m_inspect.measurement (),
             pin = m_inspect.pinned ? m_inspect.at : std::nullopt] {
              return print_design (
                s, world, layout, date, visible, title, out, fonts, pin, ruler);
            });
        }
        return;
      case A::layout_page: {
        int next = menu.first + menu.page_size * arg;
        if (next >= 0 && next < int (menu.choices.size ()))
          menu.first = next;
        return;
      }
      case A::layout_close:
        m_layout_picker = {};
        if (menu.typing ()) {
          platform::set_text_input (false);
          menu.page = Page::list;
        } else
          menu = {};
        return;
      case A::layout_copy:
      case A::layout_blank:
        menu.suggestion = m_layouts.suggest (action == A::layout_blank
                                               ? "New layout"
                                               : m_layouts.title () + " copy");
        menu.input.clear ();
        menu.page = action == A::layout_blank ? Page::blank : Page::copy;
        platform::set_text_input (true);
        return;
      case A::layout_create: {
        if (!menu.typing ())
          return;
        auto name = menu.input.empty () ? menu.suggestion : menu.input;
        if (menu.page == Page::blank) {
          m_layouts.create (m_site, {}, name);
          m_plan = {};
        } else
          m_layouts.create (m_site, m_plan, name);
        platform::set_text_input (false);
        break;
      }
      case A::layout_open: {
        if (arg < 0 || arg >= int (menu.choices.size ()))
          return;
        const auto& file = menu.choices[arg];
        if (file.file == m_layouts.active ()) {
          menu = {};
          return;
        }
        m_plan = m_layouts.open (m_site, file);
        break;
      }
      case A::layout_swap:
        if (m_layouts.previous ().empty ())
          return layout_action (A::layouts, 0);
        m_plan = m_layouts.swap (m_site);
        break;
      default:
        return;
      }
    } catch (const std::exception& e) {
      std::cerr << "Dārzs: layout change failed. " << e.what () << '\n';
      if (menu.visible ())
        menu.error = e.what ();
      else
        say ("Could not open that layout. Check Layouts.");
      return;
    }

    // Keep the eye and the point under study fixed for a direct comparison.
    m_person.plantings ({});
    bool studying = m_inspect.studying;
    auto pin = m_inspect.at;
    bool routes = m_view.routes () && m_inspect.pinned;
    menu = {};
    cancel (true);
    if ((studying || routes) && pin) {
      m_inspect.studying = studying;
      m_inspect.at = pin;
      m_inspect.pinned = true;
    }
    m_view.visibility.proposed = true;
    m_view.rain = {};
    m_changed = m_reset = true;
    compare_light ();
    invalidate ();
    say ("Opened " + m_layouts.title ());
  }

  void Garden::act (Action action, int arg, proportion_t fraction) {
    using A = Action;
    if (!finish_edit (true))
      return;
    if (m_view.editing_site &&
        (action == A::choose_tool || action == A::place) &&
        !site_feature (catalog[arg].kind)) {
      say ("Plant beds in a layout after saving the site.");
      return;
    }
    if (m_digger.approaching () && action != A::digger &&
        action != A::save_picture)
      cancel ();
    auto go = [&] (Mode mode) {
      if (m_view.sun_card && mode != Mode::plan)
        m_view.layer = Layer::terrain;
      m_view.sun_card = action == A::sun_card;
      bool studying = m_inspect.studying && mode != Mode::scan;
      const auto barrel = m_inspect.collector (m_view, m_plan) &&
                              mode != Mode::district && mode != Mode::scan
                            ? m_inspect.selected
                            : std::nullopt;
      auto destination = (studying || m_view.routes ()) && m_inspect.pinned
                           ? m_inspect.at
                           : std::nullopt;
      cancel (mode != Mode::scan);
      if (m_view.on_foot ())
        m_yaw = m_view.heading;
      if (m_view.mode == Mode::garden) {
        m_distance = m_view.distance;
        m_pitch = m_view.pitch;
      }
      m_view.go (m_site, mode, m_w, m_h);
      if (m_view.on_foot ()) {
        m_view.water = false;
        if (m_view.routes ())
          m_view.layer = Layer::terrain;
      }
      if (barrel) {
        m_inspect.selected = barrel;
        m_inspect.at = m_plan.items[*barrel].at;
        m_inspect.pinned = true;
      }
      if (m_view.layer != Layer::sun && m_view.difference) {
        m_view.difference = false;
        invalidate ();
      }
      if ((studying || m_view.routes ()) && destination) {
        m_inspect.studying = studying;
        m_inspect.at = destination;
        m_inspect.pinned = true;
      }
      if (m_view.on_foot ()) {
        m_view.target = plan (m_person.feet ());
        if (m_yaw)
          m_view.heading = *m_yaw;
      }
      if (mode == Mode::garden && m_distance) {
        m_view.distance = *m_distance;
        m_view.pitch = *m_pitch;
      }
      m_view.help = false;
      m_reset = true;
    };
    auto colour = [&] (Layer layer) {
      if ((layer == Layer::aerial && !m_site.source.aerial) ||
          (layer == Layer::drone && !m_site.source.drone))
        return;
      if (m_view.mode == Mode::scan ||
          ((layer == Layer::drone || layer == Layer::aerial) &&
           m_view.mode != Mode::plan))
        go (Mode::plan);
      m_view.layer = layer;
      if (layer != Layer::sun && m_view.difference) {
        m_view.difference = false;
        invalidate ();
      }
      m_reset = true;
    };
    if (m_view.on_foot () &&
        (action == A::layouts || action == A::routes || action == A::heat ||
         action == A::measure || action == A::difference || action == A::grid))
      go (Mode::plan);
    switch (action) {
    case A::pack:
      return pack ();
    case A::none:
      return;
    case A::site_edit:
      if (!m_site.managed () || m_view.editing_site)
        return;
      if (m_layouts.unsaved () || m_print.valid ()) {
        say ("Finish saving or printing before editing the site.");
        return;
      }
      cancel ();
      m_held.clear ();
      m_menu = {};
      m_change = Change::edit_site;
      return;
    case A::site_apply:
    case A::site_discard:
      if (m_view.editing_site) {
        cancel ();
        m_change =
          action == A::site_apply ? Change::apply_site : Change::discard_site;
      }
      return;
    case A::outing:
    case A::approach_ride:
      return approach (Ride (arg), action == A::outing);
    case A::hour:
      m_view.playing = false;
      return clock (arg * si::hour);
    case A::calendar:
      m_view.calendar = !m_view.calendar;
      return;
    case A::sun_card:
      go (Mode::plan);
      colour (Layer::sun);
      return;
    case A::sabrage:
      if (m_christmas && m_person.indoors () && !m_person.upstairs ()) {
        cancel ();
        m_held.clear ();
        m_down = false;
        m_christmas->start ();
        m_reset = true;
      }
      return;
    case A::avatar:
      m_view.avatar = arg;
      m_reset = true;
      say (looks[arg].name);
      return;
    case A::projects:
    case A::layouts:
    case A::groups:
    case A::save_group:
    case A::layout_open:
    case A::layout_copy:
    case A::layout_import:
    case A::layout_download:
    case A::layout_print:
    case A::layout_blank:
    case A::layout_create:
    case A::layout_swap:
    case A::layout_page:
    case A::layout_close:
      return layout_action (action, arg);
    case A::routes:
      if (m_inspect.studying || m_inspect.placing || m_inspect.ruling () ||
          m_inspect.selection)
        cancel ();
      if (m_view.mode == Mode::district || m_view.mode == Mode::scan)
        go (Mode::plan);
      m_view.water = false;
      m_view.help = false;
      m_view.hud = true;
      m_inspect.selected.reset ();
      colour (m_view.routes () ? Layer::terrain : Layer::routes);
      return;
    case A::hose_reach:
      if (!m_person.supply ().installed ())
        return;
      if (!m_view.routes ())
        cancel (); // A pinned walking destination remains the comparison.
      m_view.water = m_view.help = false;
      m_view.hud = true;
      if (m_view.mode != Mode::plan)
        go (Mode::plan);
      colour (Layer::hose);
      return;
    case A::departure:
      if (Station (arg) == Station::pin &&
          m_view.departure.from != Station::pin)
        m_view.departure.pin = plan (m_person.feet ());
      m_view.departure.from = Station (arg);
      m_origin_dirty = true;
      return;
    case A::visits:
      m_view.visits = std::clamp (m_view.visits + arg, 1, 50);
      return;
    case A::from_here:
      if (m_inspect.at && m_site.parcel.contains (*m_inspect.at)) {
        colour (Layer::routes);
        m_view.departure = { Station::pin, *m_inspect.at };
        m_origin_dirty = true;
        cancel ();
      } else
        say ("Pick a starting point inside the plot");
      return;
    case A::hose_fit:
    case A::hose_length: {
      if (!m_site.accepts_posts () || !m_person.supply ().installed ())
        return;
      if (!m_view.visibility.proposed)
        return say ("Show your plan to change the hose.");
      if (m_person.water ().hose != game::irrigation::Place::rack ||
          m_person.busy ())
        return say ("Hang up the hose before changing it.");
      using Service = game::WaterService;
      const auto current = m_person.supply ().service.hose_length;
      const bool reset = action == A::hose_length && !arg;
      auto next =
        std::clamp (current + arg * u::m, Service::shortest, Service::longest);
      if (action == A::hose_fit) {
        if (!m_inspect.reach)
          return;
        next = m_inspect.reach->fitting_length ().value_or (current);
      } else if (reset)
        next = m_site.hose_length;
      if (next != current || (reset && m_plan.hose != meters_t {})) {
        m_layouts.history ().remember (m_plan);
        m_plan.hose = reset ? meters_t {} : next;
        m_person.proposals (m_plan);
        save (false);
      }
      return;
    }
    case A::water:
      if (m_person.supply ().installed ()) {
        if (m_view.routes ())
          colour (Layer::terrain);
        if (m_view.on_foot () || m_view.mode == Mode::scan ||
            m_view.mode == Mode::district)
          go (Mode::plan);
        m_view.hud = true;
        m_view.water = !m_view.water;
        m_view.help = false;
        m_inspect = {};
      }
      return;
    case A::digger:
      if (m_digger.approaching ()) {
        cancel ();
      } else if (m_digger.available (m_view, m_inspect, m_person)) {
        cancel ();
        m_held.clear ();
        m_down = false;
        m_button.reset ();
        if (!m_digger.approach (m_person))
          say ("Leave room to climb onto the digger");
      }
      return;
    case A::visit_bed: {
      auto bed = bed_here ();
      cancel ();
      if (!bed || !m_person.approach (*bed))
        say (m_person.water ().armed () ? "No reachable side within hose range"
                                        : "No clear path to the bed");
      return;
    }
    case A::stairs:
      cancel ();
      if (!m_person.stairs ())
        say (m_person.water ().carrying ()
               ? "Set down the hose first"
               : "Choose a clear path to the stairs");
      return;
    case A::driveway:
    case A::enter:
    case A::toggle_door:
      cancel ();
      if (!m_person.enter (arg, action != A::toggle_door))
        say (m_person.water ().carrying () ? "Set down the hose first"
                                           : "Leave some room for the door");
      else
        m_to_driveway = action == A::driveway;
      return;
    case A::use_fixture:
      if (m_person.water ().gesture)
        return;
      if (!m_view.on_foot ())
        go (Mode::garden);
      cancel ();
      if (!m_person.use (arg))
        say (m_person.water ().armed ()
               ? "Beyond reach. Set down the hose first."
               : "No clear approach to this fitting");
      return;
    case A::garden:
      go (Mode::garden);
      return;
    case A::plan:
      go (Mode::plan);
      m_view.hud = true;
      return;
    case A::orbit:
      go (Mode::orbit);
      return;
    case A::walk:
      go (Mode::walk);
      return;
    case A::district:
      go (Mode::district);
      return;
    case A::scan:
      if (!m_site.scan_date.empty ())
        go (m_view.mode == Mode::scan ? Mode::orbit : Mode::scan);
      return;
    case A::help:
      m_view.help = !m_view.help;
      return;
    case A::close:
      m_view.help = false;
      return;
    case A::trace:
      return trace_action (TraceAction (arg));
    case A::photos:
      if (!m_site.source.photographs ()) {
        load_reference ();
        if (!m_view.reference)
          return trace_action (TraceAction::edit);
        if (m_view.mode != Mode::plan)
          go (Mode::plan);
        if (m_view.layer != Layer::terrain || m_view.water) {
          cancel ();
          m_view.water = false;
          colour (Layer::terrain);
          m_view.show_reference = true;
        } else
          m_view.show_reference = !m_view.show_reference;
        m_reset = true;
        return;
      }
      if (m_view.layer == Layer::aerial)
        colour (Layer::terrain);
      else if (m_view.layer == Layer::drone)
        colour (m_site.source.aerial ? Layer::aerial : Layer::terrain);
      else
        colour (m_site.source.drone ? Layer::drone : Layer::aerial);
      return;
    case A::choose_drone:
      colour (Layer::drone);
      return;
    case A::terrain:
      colour (Layer::terrain);
      return;
    case A::heat:
      colour (m_view.layer == Layer::sun ? Layer::terrain : Layer::sun);
      return;
    case A::difference:
      if (!m_view.visibility.proposed)
        act (A::plan_visible);
      colour (Layer::sun);
      m_view.difference = !m_view.difference;
      invalidate ();
      return;
    case A::export_csv:
      m_export = true;
      if (!m_map)
        say ("Calculating direct sun...");
      return;
    case A::run_clock:
      m_view.playing = !m_view.playing;
      return;
    case A::city:
      if (m_inspect.studying) {
        m_view.visibility.buildings = !m_view.visibility.buildings;
        m_reset = true;
        invalidate ();
      }
      return;
    case A::study_month:
    case A::study_time: {
      const auto date = study_date (m_view.day, unsigned (arg));
      if (date != m_view.day || m_view.visibility.foliage !=
                                  Season (date, m_site.latitude).in_leaf ()) {
        m_view.date (m_site, date);
        m_reset = true;
        invalidate ();
      }
      m_view.playing = false;
      if (action == A::study_time)
        clock (
          (std::clamp (int (96 * fraction.numerical_value_in (one)), 0, 95) +
           .5f) *
          step_time);
      return;
    }
    case A::time:
      m_view.playing = false;
      clock (
        std::min (24.f - 1.f / 60, fraction.numerical_value_in (one) * 24.f) *
        si::hour);
      return;
    case A::step_day:
    case A::date: {
      using namespace std::chrono;
      auto year = year_month_day (m_view.day).year ();
      auto first = sys_days (year / January / 1);
      auto value = m_view.day + days (arg);
      if (action == A::date)
        value = first + days (std::lround (fraction.numerical_value_in (one) *
                                           (year.is_leap () ? 365 : 364)));
      if (value != m_view.day) {
        m_view.date (m_site, value);
        m_reset = true;
        invalidate ();
      }
      return;
    }
    case A::cut:
      m_view.cutaway = !m_view.cutaway;
      return;
    case A::labels:
      m_view.labels = !m_view.labels;
      return;
    case A::parcel:
      m_view.boundary = !m_view.boundary;
      return;
    case A::snap:
      m_view.snap = !m_view.snap;
      hover ();
      return;
    case A::grid:
      m_view.grid = !m_view.grid;
      return;
    case A::trees:
      m_view.hide_trees = !m_view.hide_trees;
      return;
    case A::foliage:
      m_view.visibility.foliage = !m_view.visibility.foliage;
      invalidate ();
      return;
    case A::mature_crops:
      m_view.mature_crops = !m_view.mature_crops;
      m_reset = true;
      return;
    case A::plan_visible: {
      show_plan (!m_view.visibility.proposed);
      auto point = m_inspect.at;
      bool studying = m_inspect.studying;
      bool keep = (studying || m_view.routes ()) && m_inspect.pinned;
      cancel (true);
      if (keep && point) {
        m_inspect.studying = studying;
        m_inspect.pinned = true;
        m_inspect.at = point;
      }
      return;
    }
    case A::collection:
      m_view.collection = Collection (arg);
      if (m_inspect.placing)
        cancel ();
      return;
    case A::select:
    case A::select_all:
    case A::select_none:
    case A::select_one:
    case A::move_selection:
    case A::turn_selection:
    case A::align_selection:
    case A::stop_moving:
      return select_action (action, arg);
    case A::arrange:
    case A::arrange_count:
    case A::arrange_spacing:
    case A::arrange_back:
    case A::arrange_apply:
      return arrange_action (action, arg);
    case A::choose_tool: {
      auto kind = catalog[arg].kind;
      if (kind == Kind::bed)
        m_view.collection = Collection::grow;
      if (!m_view.on_foot () && m_view.mode != Mode::plan &&
          m_view.mode != Mode::orbit)
        go (Mode::plan);
      bool stop = m_inspect.placing && m_inspect.placing->kind == kind;
      cancel ();
      if (!stop) {
        if (m_view.routes ())
          colour (Layer::terrain);
        m_view.water = false;
        m_inspect.placing = Proposal::make (kind, {});
      }
      show_plan (true);
      return;
    }
    case A::sow_menu: {
      if (!m_inspect.at)
        return;
      const auto point = *m_inspect.at;
      cancel ();
      m_inspect.at = point;
      m_inspect.pinned = true;
      m_inspect.menu = Vec2 (points_value (m_x), points_value (m_y));
      return;
    }
    case A::water_bed:
    case A::harvest:
      if (auto bed = bed_here (); bed && m_view.on_foot ()) {
        cancel ();
        auto care = action == A::water_bed ? Care::water : Care::harvest;
        if (!m_person.tend (*bed, care))
          say ("Cannot tend this bed now");
      }
      return;
    case A::sow:
      tend (crops[arg]);
      return;
    case A::mulch_menu:
      if (!arg) {
        m_inspect.covering.reset ();
      } else if (auto item = bed_here ()) {
        m_inspect.covering = item->mulch.present ()
                               ? item->mulch
                               : Mulch { Covering::straw, .05f * u::m };
      }
      return;
    case A::mulch_type:
      if (auto& cover = m_inspect.covering) {
        cover->material = coverings[arg];
        if (!cover->present ())
          cover->thickness = {};
        else if (!cover->valid ())
          cover->thickness = .05f * u::m;
      }
      return;
    case A::mulch_depth:
      if (auto& cover = m_inspect.covering; cover && cover->present ())
        cover->thickness = arg * .01f * u::m;
      return;
    case A::mulch_apply:
      if (m_inspect.covering)
        tend (std::nullopt);
      return;
    case A::walk_section:
    case A::walk_to:
    case A::place:
    case A::inspect:
    case A::edit:
    case A::start_ruler: {
      const auto target =
        action == A::walk_section ? m_inspect.section_point () : m_inspect.at;
      if (!target)
        return;
      const auto p = *target;
      cancel (action == A::walk_section);
      if (m_view.on_foot () && (action == A::edit || action == A::inspect ||
                                action == A::start_ruler))
        go (Mode::plan);
      if (action == A::walk_to || action == A::walk_section) {
        if (!m_view.on_foot ())
          go (Mode::garden);
        if (!m_person.within_hose (p))
          say ("Beyond hose reach. Press X to set it down.");
        else if (!m_person.walk (p))
          say ("Choose clear ground to walk on");
      } else if (action == A::place)
        place_here (
          Proposal::make (catalog[arg].kind, p).placed (p, m_view.snap));
      else if (action == A::start_ruler) {
        m_inspect.start = p;
        m_inspect.measuring = true;
      } else {
        m_inspect.at = p;
        m_inspect.pinned = true;
        if (action == A::inspect) {
          m_inspect.studying = true;
          m_view.water = false;
          if (m_view.layer != Layer::sun)
            colour (Layer::terrain);
        }
        if (action == A::edit) {
          m_inspect.selected = m_plan.find (p);
          if (m_inspect.selected)
            m_inspect.at = m_plan.items[*m_inspect.selected].at;
        }
      }
      return;
    }
    case A::rain_depth:
      m_view.rain.rain = (arg * .001f) * u::m;
      return;
    case A::rain_loss:
      m_view.rain.efficiency = ((100 - arg) * .01f) * proportion[one];
      return;
    case A::rain_source:
      m_view.rain.source = arg;
      return;
    case A::rain_roof:
      m_view.rain.half = arg == 1;
      return;
    case A::rain_target:
      m_view.rain.target = arg;
      return;
    case A::contours:
      m_inspect.levels = !m_inspect.levels;
      return;
    case A::reverse_section:
      if (m_inspect.start && m_inspect.at && m_inspect.pinned) {
        std::swap (m_inspect.at, m_inspect.start);
        m_inspect.station = 1.f * proportion[one] - m_inspect.station;
      }
      return;
    case A::sample_section:
      m_inspect.station = fraction;
      return;
    case A::save_section:
      if (m_inspect.start && m_inspect.at && m_inspect.pinned) {
        try {
          auto profile = section (m_site, *m_inspect.start, *m_inspect.at);
          const auto dir = m_site.directory.parent_path () / "exports";
          say ("Saved " + profile.save (m_site, dir).filename ().string ());
        } catch (const std::exception& e) {
          say (e.what ());
        }
      }
      return;
    case A::measure: {
      const bool measuring = m_inspect.measuring;
      if (m_view.mode == Mode::scan)
        go (Mode::plan);
      cancel ();
      m_inspect.measuring = !measuring;
      return;
    }
    case A::deselect:
      cancel ();
      return;
    case A::back:
    case A::forward:
      if (action == A::back && m_inspect.arrangement)
        return arrange_action (A::arrange_back, 0);
      cancel ();
      if (action == A::back ? m_layouts.history ().undo (m_plan)
                            : m_layouts.history ().redo (m_plan))
        save ();
      return;
    case A::save_picture: {
      auto folder = m_site.directory.parent_path () / "review";
      fs::create_directories (folder);
      auto stamp = std::chrono::system_clock::now ().time_since_epoch ();
      m_snapshot = folder / ("Garden-" + iso (m_view.day) + "-" +
                             std::to_string (stamp.count ()) + ".png");
      return;
    }
    case A::centre:
      if (m_view.on_foot ()) {
        cancel ();
        auto d = direction_value (m_person.pose ().heading);
        m_view.heading = degrees_t (std::atan2 (d[0], -d[2]) * u::rad);
        m_view.follow (m_site);
      } else
        go (m_view.mode);
      return;
    case A::focus:
      if (m_inspect.at) {
        auto focus = *m_inspect.at;
        if (m_inspect.collector (m_view, m_plan)) {
          go (Mode::orbit);
          m_view.whole_plot = false;
          m_view.target = focus;
          m_view.distance = 9.5f * u::m;
          m_view.pitch = -32.f * u::deg;
        } else if (m_view.on_foot ())
          act (Action::walk_to);
        else {
          go (Mode::orbit);
          m_view.whole_plot = false;
          m_view.target = focus;
          m_view.distance = 12.f * u::m;
        }
      }
      return;
    default:
      break;
    }
    if (m_inspect.selection && (action == A::copy || action == A::remove))
      return select_action (action);
    if (!m_inspect.selected)
      return;
    const auto index = *m_inspect.selected;
    auto next = m_plan.items[index];
    if (next.existing && action != A::edit_field && action != A::remove)
      return;
    switch (action) {
    case A::position:
      m_inspect.position = arg != 0;
      return;
    case A::edit_field:
      if (!next.existing || Field (arg) == Field::label)
        begin_edit (Field (arg));
      return;
    case A::increase:
    case A::decrease:
      nudge (next, Field (arg), action == A::increase ? 1 : -1);
      change_item (std::move (next));
      return;
    case A::remove:
      if (next.roofed ())
        m_view.rain.source = -1;
      m_layouts.history ().remember (m_plan);
      m_plan.items.erase (m_plan.items.begin () + index);
      cancel ();
      save ();
      return;
    case A::copy:
      cancel ();
      if (m_view.on_foot ())
        go (Mode::plan);
      m_inspect.placing = next;
      say ("Choose a spot for the copy");
      return;
    default:
      return;
    }
  }
}
