#include <moppe/game/cairn.hh>
#include <moppe/game/customizer.hh>

#include <moppe/game/coins.hh>
#include <moppe/game/fleet_scale.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/hud.hh>
#include <moppe/game/pack_art.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/platform/input.hh>
#include <moppe/render/panels.hh>
#include <moppe/shared/random.hh>
#include <moppe/spatial/geometry.hh>

#include <algorithm>
#include <cmath>
#include <span>
#include <string>

namespace moppe::game {
  namespace {
    using Rect = render::ScreenRect;

    constexpr int eyes_row = 13;
    constexpr int leather_row = 14;
    constexpr int avatar_rows = 15;
    constexpr auto hiking = outfit_count + 4;
    constexpr auto look_count = hiking + 1;

    AvatarCustomization wardrobe_look (std::size_t index) {
      if (index < outfit_count)
        return AvatarCustomization::from_outfit (Outfit (index));
      if (index == hiking) {
        auto look = AvatarCustomization::from_outfit (Outfit::pine_jacket);
        look.preset = hiking;
        look.cap = 4;      // Terracotta
        look.trousers = 3; // Sand khaki
        look.pack = 0;     // Olive canvas and a rolled orange blanket
        look.neckerchief = Neckerchief::Honey;
        look.cloak = Cloak::Rust;
        return look;
      }
      auto look =
        AvatarCustomization::for_season (Season (index - outfit_count));
      look.kind = AvatarKind::Hiker;
      return look;
    }

    // Keep the existing outfit and swatch rows stable. The character
    // selector has its own row above the hiker wardrobe.
    constexpr int character_row = -2;
    constexpr int size_row = -1;
    constexpr int album = avatar_rows;
  }

  namespace wardrobe {
    constexpr int tools[] { hammock, bottle, pan, rod, matches, flashlight };
    constexpr int travel[] { boots, pogo, skis, skates };
    constexpr int food[] { mushroom, eggs, fish, berries, apple };
    // Local offers have no wardrobe tile. Keep their index into the
    // original snapshot so two uses of one object stay distinct.
    constexpr int nearby = 88;
    constexpr int columns (int count) {
      return count <= 3 ? count : count <= 6 ? 3 : count <= 8 ? 4 : 5;
    }
    constexpr Picture places[] { woods, farm, shore, woods, meadow };
    constexpr const char* habitat[] {
      "Woods", "Barn", "Water", "Spruce", "Apple tree"
    };

    bool show_back (int item) {
      return item == hammock || item == pan || item == matches || item == mail;
    }

    struct Layout {
      Rect panel, stage, tabs, rail, paper, feet;
      points_t gap, button;

      Layout (points_t w, points_t h) {
        const bool stacked = w < .97f * h;
        gap = std::clamp (std::min (w, h) * .022f, 6.f * u::pt, 16.f * u::pt);
        points_t pw = std::min (w - 2 * gap, 494.f * u::pt);
        points_t ph = std::min (h - 2 * gap, 566.f * u::pt);
        if (stacked) {
          ph = std::min (ph, std::max (310.f * u::pt, .54f * h));
          panel = { (w - pw) / 2, h - gap - ph, pw, ph };
          stage = { {}, {}, w, panel.y };
        } else {
          pw = std::min (pw,
                         std::clamp (.46f * w,
                                     std::min (310.f * u::pt, .54f * w),
                                     .55f * w));
          panel = { gap, (h - ph) / 2, pw, ph };
          stage = { pw + gap, {}, w - pw - gap, h };
        }
        button = std::clamp (stage.w * .125f, 44.f * u::pt, 60.f * u::pt);
        const points_t pad = 1.25f * gap;
        const points_t bar = std::min (
          ph * .19f, std::clamp (ph * .14f, 44.f * u::pt, 74.f * u::pt));
        tabs = { panel.x + pad, panel.y + pad, pw - 2 * pad, bar };
        rail = { tabs.x, tabs.y + bar + gap * .6f, tabs.w, bar };
        feet = { tabs.x, panel.y + ph - pad - bar, tabs.w, bar };
        paper = { tabs.x,
                  rail.y + bar + gap * .6f,
                  tabs.w,
                  feet.y - rail.y - bar - 1.2f * gap };
      }
    };
  }

  namespace {
    using render::ui::fill_rect;

    render::TextStyle ui_style (points_t size,
                                DisplayColor colour,
                                opacity_t alpha,
                                scale_factor_t tracking = 0.0f *
                                                          scale_factor[one]) {
      auto s = render::ui::make_style (size, colour, alpha);
      s.tracking = tracking.numerical_value_in (one);
      return s;
    }

    std::size_t starter_index_of (Machine machine) noexcept {
      const auto list = customization_palettes::starter_vehicles ();
      for (std::size_t i = 0; i < list.size (); ++i)
        if (list[i] == machine)
          return i;
      return 0;
    }

    std::size_t
    wrap_step (std::size_t current, int delta, std::size_t count) noexcept {
      if (count == 0)
        return 0;
      const int n = static_cast<int> (count);
      const int c = static_cast<int> (current % count);
      return static_cast<std::size_t> ((c + delta % n + n) % n);
    }

    meters_t vehicle_showcase_distance (Machine machine) noexcept {
      switch (machine) {
      case Machine::school_bus:
      case Machine::crane_truck:
      case Machine::fire_truck:
      case Machine::harvester:
      case Machine::helicopter:
      case Machine::tractor:
      case Machine::garbage_truck:
      case Machine::timber_truck:
      case Machine::plane:
      case Machine::monster_truck:
      case Machine::ice_cream_truck:
      case Machine::spaceship:
        return 9.2f * u::m;
      case Machine::nasa_shuttle:
        return 18.5f * u::m;
      case Machine::pickup:
      case Machine::rally_car:
      case Machine::police_car:
      case Machine::jeep:
      case Machine::caddy:
        return 6.4f * u::m;
      case Machine::snowmobile:
      case Machine::long_john:
        return 5.4f * u::m;
      default:
        return 4.6f * u::m;
      }
    }

    meters_t vehicle_showcase_offset_right (Machine machine) noexcept {
      switch (machine) {
      case Machine::school_bus:
      case Machine::crane_truck:
      case Machine::fire_truck:
      case Machine::harvester:
      case Machine::helicopter:
      case Machine::tractor:
      case Machine::garbage_truck:
      case Machine::timber_truck:
      case Machine::plane:
      case Machine::monster_truck:
      case Machine::ice_cream_truck:
      case Machine::spaceship:
        return 3.5f * u::m;
      case Machine::nasa_shuttle:
        return 5.8f * u::m;
      case Machine::pickup:
      case Machine::rally_car:
      case Machine::police_car:
      case Machine::jeep:
      case Machine::caddy:
        return 3.15f * u::m;
      default:
        return 1.9f * u::m;
      }
    }

    using spatial::level_dir;

    direction_t rotate_y (const direction_t& d, radians_t angle) noexcept {
      const proportion_t c = libm::cos (angle) * proportion[one];
      const proportion_t s = libm::sin (angle) * proportion[one];
      return unit_direction (
        Vec3 (direction_value (d)[0] * c.numerical_value_in (one) +
                direction_value (d)[2] * s.numerical_value_in (one),
              0.0f,
              -direction_value (d)[0] * s.numerical_value_in (one) +
                direction_value (d)[2] * c.numerical_value_in (one)));
    }

    // A forest clearing can still contain the garage. Leave room for
    // the orbit as well as the hiker, including when reopening indoors.
    position_t showcase_spot (const WorldGround& ground,
                              position_t base,
                              direction_t lens) {
      const auto boxes = ground.trunks.gather_boxes (base, 40.f * u::m);
      constexpr meters_t orbit = 3.1f * u::m;
      std::optional<plan_position_t> first_open;
      const auto outside = [&] (plan_position_t at) {
        const auto feet = ground.on_ground (at);
        const auto focus = at_height (at, y_of (feet) + 1.15f * u::m);
        // A wide vehicle shot backs the lens out through this corridor.
        // Project both ends onto the box axes and pad by the orbit radius.
        const auto sight = along (lens, 12.f * u::m);
        for (const auto& box : boxes) {
          if (box.walkable_floor)
            continue;
          const displacement_t delta = focus - box.center;
          const auto overlaps = [&] (direction_t axis, int i, meters_t room) {
            const meters_t a = quantity_cast<isq::length> (dot (delta, axis));
            const meters_t b =
              a + quantity_cast<isq::length> (dot (sight, axis));
            const meters_t extent =
              extent_value (box.half_extents)[i] * u::m + room;
            return std::min (a, b) < extent && std::max (a, b) > -extent;
          };
          if (overlaps (box.x_axis, 0, orbit) &&
              overlaps (box.z_axis, 2, orbit) &&
              overlaps (box.y_axis, 1, 1.1f * u::m))
            return false;
        }
        if (!first_open)
          first_open = at;
        // Grading blends into the field over several metres. At this
        // distance a single triangle can span the whole transition.
        // Look for natural ground in and around the orbit to keep
        // both boots clear of the seam.
        constexpr auto radius = orbit + .8f * u::m;
        for (int i = 0; i < 8; ++i) {
          const auto angle = i * .78539816f * u::rad;
          const auto pt = at + plan_displacement (radius * libm::cos (angle),
                                                  radius * libm::sin (angle));
          const auto land = ground.elevation (pt);
          const auto h = quantity_cast<isq::length> (land.delta_from_zero ());
          if (abs (h - y_of (ground.on_ground (pt))) > .022f * u::m)
            return false;
        }
        return true;
      };
      const auto spot =
        ground.open_near (plan (base), orbit, 1.f * u::m, 14.f * u::m, outside);
      return ground.on_ground (spot == plan (base) ? first_open.value_or (spot)
                                                   : spot);
    }

    bool is_starter (Machine m) noexcept {
      for (Machine s : customization_palettes::starter_vehicles ())
        if (s == m)
          return true;
      return false;
    }
  }

  void CustomizerScreen::choose_character (PlayerCustomization& custom,
                                           Action& action,
                                           int delta) {
    auto& kind = custom.avatar.kind;
    kind = static_cast<AvatarKind> (
      wrap_step (static_cast<std::size_t> (kind),
                 delta,
                 static_cast<std::size_t> (AvatarKind::Count)));
    m_row = character_row;
    m_look = Look::Outfit;
    action.avatar_changed = true;
  }

  void CustomizerScreen::restore_staged (GameSession& session) {
    if (!m_staged_machine)
      return;
    const Machine m = *m_staged_machine;
    visit (session.fleet (), m, [&] (Machine, auto& body) {
      using Body = std::remove_cvref_t<decltype (body)>;
      using State = typename Body::State;
      if constexpr (std::is_constructible_v<SavedMachineState, State>) {
        if (const auto* saved = std::get_if<State> (&m_saved_state))
          body.restore (*saved);
      }
    });
    m_staged_machine.reset ();
    m_saved_state = std::monostate {};
  }

  void CustomizerScreen::save_and_place_vehicle (GameSession& session,
                                                 const WorldGround& ground,
                                                 Machine machine) {
    if (machine == Machine::jeep && session.jeep_in_pickup ())
      unload_jeep_from_pickup (session, ground.generated.surface ());
    if (m_staged_machine == machine)
      return;
    restore_staged (session);

    // Camera-right when looking back from `m_showcase_fwd` toward the hiker:
    // keeps the showcased vehicle on the open right side, clear of the panel.
    const direction_t cam_right =
      unit_direction (cross (Vec3 (0, 1, 0), direction_value (m_showcase_fwd)));
    const meters_t side = vehicle_showcase_offset_right (machine);
    const meters_t back = machine == Machine::nasa_shuttle ? 4.6f * u::m
                          : vehicle_showcase_distance (machine) >= 9.0f * u::m
                            ? 2.4f * u::m
                            : 1.4f * u::m;
    const position_t ideal =
      m_hiker_pos +
      quantity_cast<isq::position_vector> (along (cam_right, side)) -
      quantity_cast<isq::position_vector> (along (m_showcase_fwd, back));
    const plan_position_t clear =
      ground.open_near (plan (ideal),
                        2.4f * u::m,
                        1.4f * u::m,
                        12.f * u::m,
                        [&] (plan_position_t at) {
                          return length (at - plan (m_hiker_pos)) >= side;
                        });
    m_vehicle_pos = ground.on_ground (clear);
    // Angle the vehicle 3/4 toward the camera and hiker.
    m_vehicle_fwd = rotate_y (m_showcase_fwd, 0.56f * u::rad);

    visit (session.fleet (), machine, [&] (Machine m, auto& body) {
      using Body = std::remove_cvref_t<decltype (body)>;
      using State = typename Body::State;
      if constexpr (std::is_constructible_v<SavedMachineState, State>) {
        m_saved_state = body.state ();
        if constexpr (std::same_as<Body, mov::Vehicle>) {
          const mov::BikeRig& rig =
            m == Machine::mountain_bike ? mov::mountain_bike_rig
            : m == Machine::long_john   ? mov::long_john_rig
                                        : mov::trail90_rig;
          body.set_heading (direction_value (m_vehicle_fwd));
          body.reset (position_value (
            ground.on_ground (clear, rig.ride_height () + 0.04f * u::m)));
        } else if constexpr (requires {
                               body.place (m_vehicle_pos, m_vehicle_fwd);
                             }) {
          body.place (m_vehicle_pos, m_vehicle_fwd);
        }
      }
    });
    m_staged_machine = machine;
  }

  void CustomizerScreen::begin (GameSession& session,
                                const WorldGround& ground,
                                const direction_t& sun_dir,
                                PlayerCustomization& customization,
                                bool startup,
                                Tab initial_tab,
                                std::optional<Pack> pack) {
    m_open = true;
    m_startup = startup;
    m_badges = session.badges ();
    if (!session.unlocked (customization.vehicle.starting_vehicle))
      customization.vehicle.starting_vehicle = Machine::bike;
    m_pack = std::move (pack);
    m_winter = m_pack ? winter_gear (session, ground) : std::nullopt;
    m_can_bounce = m_pack && session.can_mount_pogo ();
    const bool returning = m_tab != Tab::Avatar && m_tab != Tab::Vehicle;
    m_links.clear ();
    m_stored.clear ();
    if (m_pack) {
      for (auto load : m_pack->stored)
        m_stored.push_back (wardrobe::pail + int (load) - int (Load::pail));
      if (m_pack->letters)
        m_links.push_back (wardrobe::mail);
      if (!m_pack->items.empty ())
        m_links.push_back (wardrobe::basket);
      m_links.push_back (wardrobe::market);
      for (int i = 0; i < int (m_pack->actions.size ()); ++i) {
        const auto& action = m_pack->actions[i];
        if (action.verb != Affordance::Verb::mount_pogo &&
            std::ranges::none_of (wardrobe::tools, [&] (int tool) {
              const auto offer = pocket (tool).action.offer;
              return offer && offer->same_offer (action);
            }))
          m_links.push_back (wardrobe::nearby + i);
      }
    }
    m_from_basket = initial_tab == Tab::Market && m_tab == Tab::Market &&
                    m_from_basket && m_pack && !m_pack->items.empty ();
    if (initial_tab != Tab::Letters || m_tab != Tab::Letters)
      m_card = 0;
    m_tab = initial_tab;
    if (m_tab != Tab::Vehicle && !m_pack)
      m_tab = Tab::Avatar;
    if ((m_tab == Tab::Letters && !m_pack->letters) ||
        (m_tab == Tab::Basket && m_pack->items.empty ()))
      m_tab = Tab::Backpack;
    if (m_tab == Tab::Avatar || m_tab == Tab::Vehicle)
      m_row = m_tab == Tab::Avatar ? character_row : 0;
    else if (!returning || m_row >= wardrobe::nearby ||
             (m_row >= wardrobe::pail &&
              !std::ranges::contains (m_stored, m_row)) ||
             (m_row == wardrobe::basket && m_pack->items.empty ()) ||
             (m_row == wardrobe::mail && !m_pack->letters))
      m_row = wardrobe::hammock;
    if (m_tab == Tab::Letters)
      m_row = wardrobe::mail;
    if (m_tab == Tab::Basket)
      m_row = wardrobe::basket;
    if (m_tab == Tab::Market)
      open_market ();
    m_press.reset ();
    m_hover.reset ();
    m_undo.clear ();
    m_look = Look::Outfit;
    m_tab_blend = (initial_tab == Tab::Vehicle ? 1.0f : 0.0f) * proportion[one];
    m_orbit_yaw = 0.0f * u::rad;
    m_detail = {};
    m_back_view =
      (m_tab == Tab::Backpack && wardrobe::show_back (m_row) ? 1.f : 0.f) *
      proportion[one];
    m_preview_time = {};
    m_snow_time.reset ();
    m_orbit_pitch = 0.14f * u::rad;
    m_dragging = false;

    m_previous_mode = session.logic ().m_doing;
    m_previous_walker = session.walker ().state ();
    m_had_previous_vehicle = false;
    if (!startup) {
      if (const std::optional<Machine> driven =
            driven_machine (m_previous_mode);
          driven && is_starter (*driven)) {
        customization.vehicle.starting_vehicle = *driven;
        m_had_previous_vehicle = true;
      }
    }
    m_initial_vehicle = customization.vehicle.starting_vehicle;

    // Orient the showcase slightly toward the sun so face, jacket, and vehicle
    // paint catch crisp 3/4 warm daylight.
    const direction_t sun_h = level_dir (
      sun_dir, unit_direction (normalized (Vec3 (0.7f, 0.0f, 0.7f))));
    m_showcase_fwd = rotate_y (sun_h, 0.35f * u::rad);

    // On initial launch the default bike starts 1.2 m above the ground before
    // physics ticks: settle it cleanly onto its tyres and shift the showcase
    // a few metres clear of the parked bike so nothing floats or overlaps.
    position_t base = session.subject_position ();
    if (startup) {
      mov::Vehicle& bike = session.bike ();
      const plan_position_t bp = plan (bike.position ());
      bike.reset (position_value (
        ground.on_ground (bp, mov::trail90_rig.ride_height () + 0.04f * u::m)));
      const direction_t cam_right = unit_direction (
        cross (Vec3 (0, 1, 0), direction_value (m_showcase_fwd)));
      base =
        base +
        quantity_cast<isq::position_vector> (
          along (m_showcase_fwd, 5.3f * u::m)) +
        quantity_cast<isq::position_vector> (along (cam_right, 1.f * u::m));
    }

    // Choose a sunlit showcase anchor on open ground.
    m_hiker_pos = showcase_spot (ground, base, m_showcase_fwd);

    // Put the hiker standing visibly on foot for the live 3D preview.
    session.set_mode (Doing::on_foot ());
    session.walker ().spawn (m_hiker_pos, m_showcase_fwd);
    session.clear_controls ();

    save_and_place_vehicle (
      session, ground, customization.vehicle.starting_vehicle);
  }

  void CustomizerScreen::stage_vehicle (GameSession& session,
                                        const WorldGround& ground,
                                        Machine machine) {
    if (!m_open)
      return;
    save_and_place_vehicle (session, ground, machine);
  }

  void CustomizerScreen::finish (GameSession& session,
                                 const WorldGround& ground,
                                 const PlayerCustomization& customization) {
    if (!m_open)
      return;
    m_open = false;
    m_snow_time.reset ();
    m_dragging = false;

    const Machine chosen = customization.vehicle.starting_vehicle;
    if (m_startup) {
      // Return the preview model to its bay and start beside its door.
      restore_staged (session);
      session.set_mode (Doing::driving (chosen));
      step_out (session, chosen);
      // The staged machine has not yet had a physics step. Leave its
      // door at ground level without inheriting an airborne dismount.
      auto& walker = session.walker ();
      walker.spawn (ground.on_ground (plan (walker.position ())),
                    walker.heading ());
      session.start_on_foot ();
      session.clear_controls ();
      session.settle_camera (ground.generated.surface ());
      return;
    }
    // The preview borrows both the hiker and the machine. Trying on
    // clothes must not move either of them out of the world.
    if (chosen == m_initial_vehicle &&
        (m_had_previous_vehicle || m_previous_mode == Doing::on_foot ())) {
      restore_staged (session);
      session.walker ().restore (m_previous_walker);
      session.set_mode (m_previous_mode);
    } else {
      m_staged_machine.reset ();
      m_saved_state = std::monostate {};
      session.set_mode (Doing::on_foot ());
      const displacement_t delta =
        quantity_cast<isq::displacement> (m_vehicle_pos - m_hiker_pos);
      const direction_t to_vehicle =
        length2 (displacement_value (delta)) > 1e-6f
          ? level_dir (direction_of (delta), m_showcase_fwd)
          : m_showcase_fwd;
      session.walker ().spawn (m_hiker_pos, to_vehicle);
    }
    session.clear_controls ();
    session.settle_camera (ground.generated.surface ());
  }

  void CustomizerScreen::abort (GameSession& session) {
    if (!m_open)
      return;
    restore_staged (session);
    m_open = false;
    m_snow_time.reset ();
    m_dragging = false;
  }

  void CustomizerScreen::tick (seconds_t dt) noexcept {
    if (!m_open || !std::isfinite (seconds_value (dt)) || dt <= 0.0f * u::s)
      return;
    m_preview_time += dt;
    if (m_snow_time) {
      *m_snow_time += dt;
      if (*m_snow_time >= 8.f * u::s)
        m_snow_time.reset ();
    }
    const proportion_t target =
      (m_tab == Tab::Vehicle ? 1.0f : 0.0f) * proportion[one];
    const proportion_t k =
      std::min (1.0f, 7.5f * seconds_value (dt)) * proportion[one];
    const bool portrait =
      m_tab == Tab::Avatar &&
      (m_row == 1 || m_row == 2 || m_row == 3 ||
       (m_row >= 10 && m_row <= eyes_row) || m_look == Look::Portrait);
    const bool cloak =
      m_tab != Tab::Vehicle &&
      (m_look == Look::Back || (m_tab == Tab::Avatar && m_row == 7) ||
       (m_tab == Tab::Backpack && wardrobe::show_back (m_row)));
    const bool pack = m_tab == Tab::Avatar && m_row == 6;
    const bool collar = m_tab == Tab::Avatar && m_row == 8;
    const auto detail = (portrait ? 1.f
                         : collar ? .82f
                         : pack   ? .52f
                                  : 0.f) *
                        proportion[one];
    m_detail += (detail - m_detail) * k.numerical_value_in (one);
    const auto step = (2.1f * seconds_value (dt)) * proportion[one];
    m_back_view = std::clamp (m_back_view + (pack || cloak ? step : -step),
                              0.f * proportion[one],
                              1.f * proportion[one]);
    m_tab_blend =
      m_tab_blend + (target - m_tab_blend) * k.numerical_value_in (one);
  }

  AvatarCustomization
  CustomizerScreen::preview_style (AvatarCustomization style) const {
    // Put the glasses back as soon as the player leaves the eye palette.
    if (m_tab == Tab::Avatar && m_row == eyes_row)
      style.eyewear = Eyewear::None;
    return style;
  }

  void
  CustomizerScreen::stage_preview (FrameView& frame,
                                   const AvatarCustomization& style,
                                   const WorldGround& ground) const noexcept {
    frame.actors.preview_time = m_preview_time;
    frame.visibility.undergrowth = false;
    if (m_staged_machine && style.size != AvatarSize::Normal) {
      const auto size =
        style.vehicle_scale (*m_staged_machine).numerical_value_in (one);
      visit (frame.actors.fleet, *m_staged_machine, [&] (Machine, auto& pose) {
        // The borrowed vehicle was parked on a different patch of ground.
        const auto site =
          plan (m_hiker_pos + (m_vehicle_pos - m_hiker_pos) * size);
        const auto& tyres = machine_kind (*m_staged_machine).tyres;
        const auto height = (tyres.rear_radius - y_of (tyres.rear)) * size;
        const auto shift = ground.on_ground (site, height) - pose.position;
        pose.position += shift;
        if constexpr (requires { pose.trailer_position; })
          pose.trailer_position += shift;
      });
    }
    if (!frame.actors.walker)
      return;
    frame.actors.walker->sitting = {};
    frame.actors.walker->point_hand = {};
    frame.actors.walker->flashlight =
      m_tab == Tab::Backpack && m_row == wardrobe::flashlight;
    frame.actors.walker->runners = m_previous_walker.runners;
    if (m_tab == Tab::Backpack && m_row <= wardrobe::skates) {
      using R = Walker::Runners;
      frame.actors.walker->runners = { m_row == wardrobe::skates ? R::skates
                                       : m_row == wardrobe::skis ? R::skis
                                                                 : R::boots };
    }
    frame.actors.walker->adjusting_pack =
      style.gardener () ? 0.f * proportion[one]
                        : pack_adjustment (m_preview_time + 2.6f * u::s);
    const auto t = m_back_view.numerical_value_in (one);
    // Show one sleeve and the side of the pack in the full-length
    // view. Face the lens for the portrait.
    frame.actors.walker->heading =
      rotate_y (m_showcase_fwd,
                (.29f * (1.f - m_detail.numerical_value_in (one)) +
                 2.50f * t * t * (3.f - 2.f * t)) *
                  u::rad);
    if (m_tab == Tab::Avatar && m_row == eyes_row) {
      // On a wide phone the lens is well to one side of the portrait.
      // Face the lens at rest, while still allowing a drag to orbit.
      const auto toward = frame.camera.position - m_hiker_pos;
      if (toward.magnitude () > .001f * u::m)
        frame.actors.walker->heading = rotate_y (
          level_dir (direction_of (toward), m_showcase_fwd), -m_orbit_yaw);
      frame.actors.walker->look_aside = {};
      frame.actors.walker->look_pitch = {};
      frame.actors.walker->adjusting_pack = {};
    }

    if (m_tab == Tab::Backpack &&
        (m_row == wardrobe::rod || m_row == wardrobe::bottle)) {
      auto& walker = *frame.actors.walker;
      walker.adjusting_pack = {};
      walker.runners = {};
      walker.canteen.reset ();
      walker.rod.reset ();
      if (m_row == wardrobe::rod) {
        // Keep the float hanging from the tip. No cast enters the world.
        walker.rod = RodPose { .raise = .72f * inclination[u::rad],
                               .water = walker.position,
                               .out = {} };
      } else {
        walker.canteen =
          CanteenPose { .mode = CanteenPose::Mode::drinking,
                        .filtered = m_pack->canteen == Canteen::State::filtered,
                        .progress = .145f * proportion[one] };
      }
    }
    if (!snow_scene () && m_tab == Tab::Backpack && m_row == wardrobe::pogo) {
      const auto& walker = *frame.actors.walker;
      frame.actors.pogo = PogoPose {
        .position = walker.position,
        .heading = walker.heading,
        .compression =
          (.48f + .24f * libm::sin (m_preview_time * (5.f * u::rad / u::s))) *
          proportion[one]
      };
      frame.actors.walker.reset ();
    }
    if (m_snow_time) {
      auto& santa = *frame.actors.walker;
      santa.heading = m_showcase_fwd;
      santa.adjusting_pack = {};
      const auto t = seconds_value (*m_snow_time);
      const auto lift = std::clamp (std::min (t - 1.4f, 4.5f - t), 0.f, 1.f);
      santa.look_pitch = .56f * lift * inclination[u::rad];
      for (int i = 0; i < 2; ++i) {
        santa.point_hand[i] = lift * proportion[one];
        const auto side = rotate_y (m_showcase_fwd, (i ? 1.f : -1.f) * u::rad);
        santa.point_dir[i] = unit_direction (
          normalized (direction_value (side) + Vec3 (0, .9f, 0)));
      }
    }

    // Keep colours readable in shade and after sunset. A small, warm
    // fill follows the orbit, just above the hiker to camera left.
    const auto avatar = 1.f - m_tab_blend.numerical_value_in (one);
    if (avatar < .01f)
      return;
    auto& light = frame.lighting;
    light.lamp_position =
      m_hiker_pos + quantity_cast<isq::position_vector> (
                      displacement (Vec3 (0, 1.97f, 0)) -
                      along (frame.camera.forward, 1.18f * u::m) -
                      along (frame.camera.right, .64f * u::m));
    light.lamp_reach = 4.65f * u::m;
    light.lamp_color = scale_display (DisplayColor (1.f, .95f, .89f),
                                      avatar * scale_factor[one]);
  }

  position_t
  CustomizerScreen::portrait_target (position_t feet) const noexcept {
    if (m_tab == Tab::Backpack && m_row == wardrobe::rod)
      return at_height (plan (feet), y_of (feet) + 1.45f * u::m);
    if (m_tab == Tab::Backpack && m_row == wardrobe::pogo)
      return at_height (plan (feet), y_of (feet) + 1.14f * u::m);
    const auto rise = m_tab == Tab::Avatar && m_row == eyes_row ? .76f : .61f;
    const meters_t height =
      .92f * u::m + rise * u::m * m_detail.numerical_value_in (one);
    return at_height (plan (feet), y_of (feet) + height);
  }

  FrameDepthOfField
  CustomizerScreen::focus (const FrameCameraReading& camera,
                           scale_factor_t size) const noexcept {
    // The lens stays sharp out to 1.85 times its focus distance.
    // Leave room for a hat brim, ears and the far side of the pack.
    const auto subject =
      m_hiker_pos + (portrait_target (m_hiker_pos) - m_hiker_pos) *
                      size.numerical_value_in (one);
    const meters_t depth = quantity_cast<isq::length> (
      dot (subject - camera.position, camera.forward));
    return {
      .focus_distance = .625f * depth,
      .max_blur = (9.f + 2.5f * m_detail.numerical_value_in (one)) * u::pt,
      .far_strength = 1.f * proportion[one] - m_tab_blend,
    };
  }

  void CustomizerScreen::step_row (int delta,
                                   PlayerCustomization& customization,
                                   Action& act) {
    if (m_tab == Tab::Avatar) {
      AvatarCustomization& a = customization.avatar;
      if (m_row == character_row) {
        choose_character (customization, act, delta);
        return;
      }
      if (m_row == size_row) {
        a.size = static_cast<AvatarSize> (
          wrap_step (static_cast<std::size_t> (a.size),
                     delta,
                     static_cast<std::size_t> (AvatarSize::Count)));
        m_look = Look::Outfit;
        act.avatar_changed = true;
        return;
      }
      if (m_row == album) {
        if (!m_favourites.empty ()) {
          const auto current = std::ranges::find (m_favourites, a);
          a = m_favourites[wrap_step (
            current - m_favourites.begin (), delta, m_favourites.size ())];
          act.avatar_changed = true;
        }
        return;
      }
      if (a.tailored ()) {
        m_look = static_cast<Look> (
          wrap_step (static_cast<std::size_t> (m_look), delta, 3));
        return;
      }
      const auto step_style = [&]<class E> (E& choice) {
        choice =
          static_cast<E> (wrap_step (static_cast<std::size_t> (choice),
                                     delta,
                                     static_cast<std::size_t> (E::Count)));
        act.avatar_changed = true;
      };
      switch (m_row) {
      case 0: {
        const auto next = wrap_step (a.preset, delta, look_count);
        if (next < outfit_count) {
          a.apply_preset (static_cast<Outfit> (next));
        } else {
          auto look = wardrobe_look (next);
          look.size = a.size;
          look.skin = a.skin;
          look.hair = a.hair;
          look.eyes = a.eyes;
          look.leather = a.leather;
          look.physique = a.physique;
          look.facial_hair = a.facial_hair;
          a = look;
        }
        act.avatar_changed = true;
        break;
      }
      case 1:
        a.skin =
          wrap_step (a.skin, delta, customization_palettes::skins ().size ());
        act.avatar_changed = true;
        break;
      case 2:
        a.hair =
          wrap_step (a.hair, delta, customization_palettes::hairs ().size ());
        act.avatar_changed = true;
        break;
      case 3:
        a.hairstyle = HairStyle::Cap;
        a.cap =
          wrap_step (a.cap, delta, customization_palettes::caps ().size ());
        act.avatar_changed = true;
        break;
      case 4:
        a.jacket = wrap_step (
          a.jacket, delta, customization_palettes::jackets ().size ());
        act.avatar_changed = true;
        break;
      case 5:
        a.trousers = wrap_step (
          a.trousers, delta, customization_palettes::trousers ().size ());
        act.avatar_changed = true;
        break;
      case 6:
        a.pack =
          wrap_step (a.pack, delta, customization_palettes::packs ().size ());
        act.avatar_changed = true;
        break;
      case 7:
        step_style (a.cloak);
        break;
      case 8:
        step_style (a.neckerchief);
        break;
      case 9:
        step_style (a.physique);
        break;
      case 10:
        step_style (a.hairstyle);
        break;
      case 11:
        step_style (a.facial_hair);
        break;
      case 12:
        step_style (a.eyewear);
        break;
      case eyes_row:
        a.eyes =
          wrap_step (a.eyes, delta, customization_palettes::eyes ().size ());
        act.avatar_changed = true;
        break;
      case leather_row:
        a.leather = wrap_step (
          a.leather, delta, customization_palettes::leathers ().size ());
        act.avatar_changed = true;
        break;
      default:
        break;
      }
      return;
    }

    VehicleCustomization& v = customization.vehicle;
    VehiclePaint& vp = v.active ();
    switch (m_row) {
    case 0: {
      const auto starters = customization_palettes::starter_vehicles ();
      const std::size_t cur = starter_index_of (v.starting_vehicle);
      auto next = cur;
      do {
        next = wrap_step (next, delta < 0 ? -1 : 1, starters.size ());
      } while (unlock_badges (starters[next]) > m_badges && next != cur);
      v.starting_vehicle = starters[next];
      act.vehicle_changed = true;
      break;
    }
    case 1:
      vp.paint = wrap_step (
        vp.paint, delta, customization_palettes::vehicle_paints ().size ());
      vp.touch ();
      break;
    case 2:
      vp.finish = static_cast<PaintFinish> (wrap_step (
        static_cast<std::size_t> (vp.finish), delta, paint_finish_count));
      vp.touch ();
      break;
    case 3:
      vp.rims = static_cast<RimStyle> (
        wrap_step (static_cast<std::size_t> (vp.rims), delta, rim_style_count));
      vp.touch ();
      break;
    default:
      break;
    }
  }

  CustomizerScreen::Action CustomizerScreen::handle_key (
    platform::Key key, bool down, PlayerCustomization& customization) {
    using platform::Key;
    Action act;
    if (!m_open)
      return act;
    act.consumed = true;
    if (!down)
      return act;

    if (snow_scene ()) {
      m_snow_time.reset ();
      return act;
    }
    if (key == Key::C && m_tab == Tab::Avatar &&
        customization.avatar.kind == AvatarKind::Santa) {
      m_snow_time = seconds_t {};
      m_dragging = false;
      return act;
    }
    if (key == Key::X && !m_startup) {
      if (m_tab == Tab::Avatar)
        act.finished = true;
      else {
        m_tab = Tab::Avatar;
        m_row = character_row;
        m_look = Look::Outfit;
        act.tab_changed = true;
      }
      return act;
    }
    if (key == Key::Tab) {
      m_tab = (m_tab == Tab::Avatar) ? Tab::Vehicle : Tab::Avatar;
      m_row = m_tab == Tab::Avatar ? character_row : 0;
      act.tab_changed = true;
      return act;
    }
    if (key == Key::One) {
      if (m_tab != Tab::Avatar) {
        m_tab = Tab::Avatar;
        m_row = character_row;
        act.tab_changed = true;
      }
      return act;
    }
    if (key == Key::Two) {
      if (m_tab != Tab::Vehicle) {
        m_tab = Tab::Vehicle;
        m_row = 0;
        act.tab_changed = true;
      }
      return act;
    }
    if ((m_tab == Tab::Market || m_tab == Tab::Letters ||
         m_tab == Tab::Basket) &&
        (key == Key::Escape || key == Key::Backspace || key == Key::I)) {
      back_to_pack ();
      return act;
    }
    if (key == Key::I && m_pack &&
        customization.vehicle.starting_vehicle == m_initial_vehicle) {
      if (m_tab == Tab::Backpack)
        act.finished = true;
      else {
        m_tab = Tab::Backpack;
        m_row = wardrobe::hammock;
        m_look = Look::Outfit;
      }
      return act;
    }
    if (m_tab == Tab::Basket || m_tab == Tab::Letters) {
      const bool letters = m_tab == Tab::Letters;
      const int count =
        letters ? int (letter_count) : int (m_pack->items.size ());
      const int stride = letters ? 2 : wardrobe::columns (count);
      if (key == Key::E || key == Key::Enter || key == Key::Space) {
        if (letters) {
          act.letter = Letter (m_card);
          act.finished = true;
        } else {
          m_row = wardrobe::food[m_pack->items[m_card].goods];
          open_market ();
        }
      } else if (key == Key::Left || key == Key::Right)
        m_card = wrap_step (m_card, key == Key::Left ? -1 : 1, count);
      else if (key == Key::Up || key == Key::Down) {
        const int col = m_card % stride;
        const int rows = 1 + (count - 1 - col) / stride;
        m_card =
          col +
          stride * wrap_step (m_card / stride, key == Key::Up ? -1 : 1, rows);
      }
      return act;
    }
    if (key == Key::Enter || key == Key::Space || key == Key::Escape ||
        (!m_startup && key == Key::Y)) {
      act.finished = true;
      return act;
    }
    if (m_tab == Tab::Backpack || m_tab == Tab::Market) {
      using namespace wardrobe;
      if (key == Key::E) {
        const auto action = pocket (m_row).action;
        if (action.use == WheelAction::sell)
          open_market ();
        else if (action.use == WheelAction::mail ||
                 action.use == WheelAction::basket) {
          m_tab = action.use == WheelAction::mail ? Tab::Letters : Tab::Basket;
          m_card = 0;
          if (m_tab == Tab::Letters)
            for (int i = 0; i < int (letter_count); ++i)
              if ((*m_pack->letters)[i].carried)
                m_card = i;
        } else
          return action;
      } else if (key == Key::Left || key == Key::Right || key == Key::Up ||
                 key == Key::Down) {
        const std::span<const int> rows[] {
          tools, travel, food, m_stored, m_links
        };
        const auto* current = std::ranges::find_if (
          rows, [&] (auto row) { return std::ranges::contains (row, m_row); });
        if (current == std::end (rows))
          return act;
        const auto col =
          std::size_t (std::ranges::find (*current, m_row) - current->begin ());
        const int step = key == Key::Left || key == Key::Up ? -1 : 1;
        if (m_tab == Tab::Market || key == Key::Left || key == Key::Right)
          m_row = (*current)[wrap_step (col, step, current->size ())];
        else {
          auto row = current - rows;
          do {
            row = wrap_step (row, step, std::size (rows));
          } while (rows[row].empty ());
          const auto next = rows[row];
          m_row = next[std::min (col, next.size () - 1)];
        }
      }
      return act;
    }
    if (m_tab == Tab::Avatar && key == Key::G) {
      remember (customization.avatar);
      choose_character (customization, act, 1);
      return act;
    }
    const bool up = key == Key::W || key == Key::Up;
    if (up || key == Key::S || key == Key::Down) {
      const int first = m_tab == Tab::Avatar ? character_row : 0;
      const int count = m_tab == Tab::Vehicle              ? 4
                        : customization.avatar.tailored () ? 3
                                                           : avatar_rows + 2;
      m_row = first + (m_row - first + (up ? count - 1 : 1)) % count;
      m_look = Look::Outfit;
      return act;
    }
    const bool left = key == Key::A || key == Key::Left;
    if (left || key == Key::D || key == Key::Right) {
      const auto before = customization.avatar;
      step_row (left ? -1 : 1, customization, act);
      if (before != customization.avatar)
        remember (before);
      return act;
    }
    if (key == Key::R) {
      if (m_tab == Tab::Avatar && customization.avatar.tailored ()) {
        m_row = 0;
        step_row (1, customization, act);
        return act;
      }
      advance_lcg (m_rng);
      if (m_tab == Tab::Avatar) {
        remember (customization.avatar);
        customization.avatar.randomize (m_rng);
        act.avatar_changed = true;
      } else {
        customization.vehicle.randomize (m_rng);
        act.vehicle_changed = true;
      }
      return act;
    }
    return act;
  }

  void CustomizerScreen::remember (const AvatarCustomization& before) {
    if (m_undo.size () == 32)
      m_undo.erase (m_undo.begin ());
    m_undo.push_back (before);
  }

  void CustomizerScreen::open_market () {
    if (m_tab != Tab::Market)
      m_from_basket = m_tab == Tab::Basket;
    m_tab = Tab::Market;
    if (m_row < wardrobe::mushroom || m_row > wardrobe::apple) {
      const auto& stock = m_pack->stock;
      const auto held =
        std::ranges::find_if (stock, [] (int n) { return n > 0; });
      m_row = held == stock.end ()
                ? int (wardrobe::mushroom)
                : wardrobe::mushroom + int (held - stock.begin ());
    }
  }

  void CustomizerScreen::back_to_pack () {
    if (m_tab == Tab::Market && m_from_basket) {
      m_tab = Tab::Basket;
      const auto& items = m_pack->items;
      const auto found = std::ranges::find (
        items, Pack::Goods (m_row - wardrobe::mushroom), &Pack::Item::goods);
      if (m_card >= int (items.size ()) ||
          wardrobe::food[items[m_card].goods] != m_row)
        m_card = found == items.end () ? 0 : int (found - items.begin ());
      m_row = wardrobe::basket;
    } else
      m_tab = Tab::Backpack;
    m_from_basket = false;
  }

  // Inactive pockets show the habitat where a tool works. An active
  // pocket carries the exact offer seen before staging the preview.
  CustomizerScreen::Pocket CustomizerScreen::pocket (int item) const {
    using Pic = wardrobe::Picture;
    using W = WheelAction;
    const auto& pack = *m_pack;
    const auto use = [] (int pic, const char* word, W::Kind kind) -> Pocket {
      return { pic, word, { .consumed = true, .finished = true, .use = kind } };
    };
    if (item <= Pic::skates) {
      constexpr W::Kind gear[] { W::boots, W::pogo, W::skis, W::skates };
      if (m_winter == gear[item])
        return use (item, "Put on", gear[item]);
      if (item == Pic::pogo && m_can_bounce)
        return use (item, "Bounce", W::pogo);
      if (item == Pic::skates || item == Pic::skis) {
        const bool skate = item == Pic::skates;
        const auto& runners = m_previous_walker.runners;
        if (skate ? runners.skating () : runners.skiing ())
          return use (Pic::boots, "Take off", W::boots);
        return skate ? Pocket { Pic::ice, "Ice" }
                     : Pocket { Pic::snow, "Snow" };
      }
      return { item, item == Pic::boots ? "Wearing" : "Pogo" };
    }
    if (item == Pic::mail)
      return use (Pic::mail, "Letters", W::mail);
    if (item == Pic::basket)
      return use (Pic::basket, "Basket", W::basket);
    if (item == Pic::market)
      return use (Pic::market, "Market", W::sell);
    if (item == Pic::flashlight)
      return {
        item,
        pack.flashlight ? "Switch off" : "Switch on",
        { .consumed = true, .finished = true, .toggle_flashlight = true }
      };
    if (item >= Pic::pail && item <= Pic::pot)
      return { item,
               "Put down",
               { .consumed = true,
                 .finished = true,
                 .put_down = Load (item - Pic::pail + int (Load::pail)) } };
    if (item >= wardrobe::nearby) {
      const auto& offer = pack.actions[item - wardrobe::nearby];
      return { item,
               camp_verb (offer),
               { .consumed = true, .finished = true, .offer = offer } };
    }
    if (item >= Pic::mushroom && item <= Pic::apple) {
      const auto goods = Pack::Goods (item - Pic::mushroom);
      if (m_tab == Tab::Market) {
        if (pack.stock[goods])
          return { item,
                   "Sell 1",
                   { .consumed = true, .finished = true, .sale = goods } };
        return { wardrobe::places[goods], wardrobe::habitat[goods] };
      }
      if (pack.gather && ((goods == Pack::mushroom &&
                           pack.gather->verb == Affordance::Verb::pick) ||
                          (goods == Pack::egg &&
                           pack.gather->verb == Affordance::Verb::take_egg)))
        return { item,
                 goods == Pack::egg ? "Take" : "Pick",
                 { .consumed = true, .finished = true, .offer = pack.gather } };
      if (pack.harvest && pack.harvest->goods == goods)
        return {
          item,
          "Pick",
          { .consumed = true, .finished = true, .harvest = pack.harvest }
        };
      if (pack.stock[goods])
        return use (Pic::market, "Market", W::sell);
      if (goods == Pack::mushroom)
        return use (Pic::woods, "Find mushrooms", W::scan);
      return { wardrobe::places[goods], wardrobe::habitat[goods] };
    }
    using enum Affordance::Verb;
    using Moment = Affordance::Moment;
    for (const auto& act : pack.actions) {
      const char* label = nullptr;
      switch (item) {
      case Pic::hammock:
        if (act.verb == hang_hammock)
          label = "Hang";
        if (act.verb == take_down_hammock)
          label = "Pack up";
        break;
      case Pic::rod:
        if (act.verb == cast)
          label = "Cast";
        if (act.verb == tend_line)
          label = act.moment == Moment::strike ? "Strike" : "Reel in";
        break;
      case Pic::pan:
        if (act.verb == cook)
          label = act.moment == Moment::turn ? "Turn"
                  : act.moment == Moment::eat || act.moment == Moment::burnt
                    ? "Eat"
                    : "Cook";
        break;
      case Pic::bottle:
        if (act.verb == take_water)
          label = "Fill";
        if (act.verb == filter_water)
          label = "Filter";
        if (act.verb == drink_water)
          label = "Drink";
        break;
      case Pic::matches:
        if (act.verb == light_fire)
          label = "Light fire";
        if (act.verb == douse_fire)
          label = "Put out";
        break;
      }
      if (label)
        return { item,
                 label,
                 { .consumed = true, .finished = true, .offer = act } };
    }
    if (item == Pic::hammock)
      return use (Pic::trees, "Find trees", W::scan);
    if (item == Pic::pan) {
      if (!pack.stock[Pack::mushroom] && !pack.stock[Pack::egg] &&
          !pack.stock[Pack::fish])
        return use (Pic::mushroom, "Find mushrooms", W::scan);
      for (const auto& act : pack.actions)
        if (act.verb == light_fire)
          return { Pic::matches,
                   "Light fire",
                   { .consumed = true, .finished = true, .offer = act } };
      return { Pic::fire, "Fire" };
    }
    if (item == Pic::matches)
      return { Pic::fire, "Camp" };
    if (item == Pic::bottle && pack.canteen == Canteen::State::filtering)
      return { Pic::bottle, "Filtering" };
    return { Pic::shore, "Water" };
  }

  // A single set of pockets for painting, hit testing and drag sources.
  struct CustomizerScreen::Panel : wardrobe::Layout {
    using Pic = wardrobe::Picture;
    enum Command {
      dress,
      inventory,
      back,
      card,
      ride,
      row,
      choose,
      item,
      rotate,
      shuffle,
      revert,
      save,
      done,
      link,
      primary,
      previous,
      next,
      show_snow,
      inactive
    };
    struct Tile {
      Rect rect;
      Command command;
      int value;
      int picture;
      bool selected = false;
      std::string caption;
      DisplayColor tint { 1, 1, 1 };
      int count = -1;
      std::optional<AvatarCustomization> outfit;
      bool ready = false;
    };
    std::vector<Tile> tiles;
    std::string title;
    Rect heading;

    const Tile* hit (points_t x, points_t y) const {
      for (const auto& tile : tiles)
        if (tile.rect.contains_half_open (x, y))
          return &tile;
      return nullptr;
    }

    static Rect cell (Rect r, int i, int columns, int rows = 1) {
      r.w /= columns;
      r.h /= rows;
      r.x += r.w * (i % columns);
      r.y += r.h * (i / columns);
      return r;
    }

    Panel (const CustomizerScreen& s,
           const PlayerCustomization& custom,
           points_t w,
           points_t h)
        : Layout (w, h) {
      namespace colours = customization_palettes;
      const auto& a = custom.avatar;
      const int index = s.m_row;
      const bool vehicle = s.m_tab == Tab::Vehicle;
      const bool stall = s.m_tab == Tab::Market;
      const bool avatar = s.m_tab == Tab::Avatar;
      const bool bag = !avatar && !vehicle;
      const bool packed =
        s.m_pack && custom.vehicle.starting_vehicle == s.m_initial_vehicle;
      tiles.reserve (32);
      const auto add = [&] (Rect r,
                            Command c,
                            int value,
                            int picture,
                            bool on = false,
                            std::string label = {}) -> Tile& {
        return tiles.emplace_back (
          Tile { r, c, value, picture, on, std::move (label) });
      };
      const int n = packed ? 3 : 2;
      if (packed)
        add (cell (tabs, 0, n),
             inventory,
             bag ? index : Pic::hammock,
             Pic::bag,
             bag,
             "Pack");
      add (cell (tabs, n - 2, n),
           dress,
           avatar ? index : character_row,
           Pic::hanger,
           avatar,
           "Dress");
      add (cell (tabs, n - 1, n),
           ride,
           vehicle ? index : 0,
           Pic::car,
           vehicle,
           "Ride");
      const auto corner = [&] (bool right, bool bottom) -> Rect {
        return { stage.x + (right ? stage.w - gap - button : gap),
                 bottom ? stage.h - gap - button : gap,
                 button,
                 button };
      };
      add (corner (true, false), done, 0, s.m_startup ? Pic::play : -1);
      if (!vehicle)
        add (corner (false, false), rotate, 0, Pic::turn);
      const bool saved = std::ranges::contains (s.m_favourites, a);
      if (avatar && index != album)
        add (
          corner (true, true), save, 0, saved ? Pic::heart : Pic::empty_heart);
      if (avatar && !s.m_undo.empty ())
        add (corner (false, true), revert, 0, Pic::undo);
      auto die = corner (false, false);
      if (avatar)
        die.y += button + gap;
      if (avatar && a.kind == AvatarKind::Santa)
        add (die, show_snow, 0, Pic::snow);
      else if (vehicle || (avatar && !a.tailored ()))
        add (die, shuffle, 0, Pic::dice);
      if (vehicle)
        add (feet, done, 0, Pic::play, false, s.m_startup ? "Play" : "Done");

      if (s.m_tab == Tab::Letters)
        paper.h = feet.y + feet.h - paper.y;
      auto grid = paper;
      grid.x += gap * .55f;
      grid.w -= gap * 1.1f;
      grid.y += gap * .45f;
      grid.h -= gap * .9f;
      if (bag) {
        const auto& pack = *s.m_pack;
        if (s.m_tab != Tab::Backpack)
          add (cell (rail, 0, 2), back, 0, Pic::left, false, "Back");
        if (s.m_tab == Tab::Letters) {
          add (cell (rail, 1, 2), inactive, 0, Pic::mail, false, "From Signe");
          constexpr Pic stories[] {
            Pic::shore, Pic::fire, Pic::trees, Pic::meadow
          };
          for (int i = 0; i < int (letter_count); ++i) {
            const auto& page = (*pack.letters)[i];
            auto& stamp = add (cell (grid, i, 2, 2),
                               card,
                               i,
                               stories[i],
                               s.m_card == i,
                               page.title);
            if (!page.reply.empty ())
              stamp.count = 0;
          }
          return;
        }
        if (s.m_tab == Tab::Basket) {
          add (cell (rail, 1, 2), inactive, 0, Pic::basket, false, "Basket");
          const int count = int (pack.items.size ());
          const int cols = wardrobe::columns (count);
          const int rows = (count + cols - 1) / cols;
          const auto& choice = pack.items[s.m_card];
          heading = cell (grid, 0, 1, 5);
          title = choice.name + choice.measurement ();
          grid.y += heading.h;
          grid.h -= heading.h;
          for (int i = 0; i < count; ++i) {
            const auto& held = pack.items[i];
            add (cell (grid, i, cols, rows),
                 card,
                 i,
                 wardrobe::food[held.goods],
                 i == s.m_card)
              .count = held.count;
          }
          add (feet, primary, 0, Pic::market, true, "Market");
          return;
        }
        const auto focus = s.pocket (index);
        auto& button = add (feet,
                            focus.action.finished ? primary : inactive,
                            index,
                            focus.picture,
                            focus.action.finished,
                            focus.word);
        if (focus.action.use == WheelAction::sell && index != Pic::market) {
          button.picture = index;
          button.caption = std::string ("Trade with ") +
                           Pack::orders[index - Pic::mushroom].buyer;
        } else if (index == Pic::mail || index == Pic::market ||
                   index == Pic::basket)
          button.caption = "Open";
        const int rows = s.m_stored.empty () ? 3 : 4;
        auto stock = cell (grid, 1, 1, rows);
        if (stall) {
          add (cell (rail, 1, 2),
               inactive,
               0,
               Pic::market,
               false,
               balance (pack.coins));
          heading = cell (grid, 0, 1, 5);
          const auto& order = Pack::orders[index - Pic::mushroom];
          title = std::string (order.buyer) + "   /   " + order.item;
          stock = { grid.x, grid.y + heading.h, grid.w, grid.h - heading.h };
        }
        for (int i = 0; i < Pack::goods_count; ++i) {
          const int id = wardrobe::food[i];
          auto& food =
            add (cell (stock, i, Pack::goods_count), item, id, id, index == id);
          const auto action = s.pocket (id).action;
          food.count = pack.stock[i]                    ? pack.stock[i]
                       : action.offer || action.harvest ? -1
                                                        : -2;
          food.ready = action.offer || action.harvest;
          if (stall)
            food.caption = "+" + std::to_string (Pack::orders[i].price);
        }
        if (stall)
          return;
        constexpr int tool_count = std::size (wardrobe::tools);
        for (int i = 0; i < tool_count; ++i) {
          const int tool = wardrobe::tools[i];
          const auto focus = s.pocket (tool);
          auto& slot =
            add (cell (rail, i, tool_count), item, tool, tool, index == tool);
          slot.ready = focus.action.offer && focus.picture == tool;
          if (tool == Pic::flashlight && pack.flashlight)
            slot.count = 0;
        }
        const auto& runners = s.m_previous_walker.runners;
        const auto worn = runners.skating ()  ? Pic::skates
                          : runners.skiing () ? Pic::skis
                                              : Pic::boots;
        const int count = std::size (wardrobe::travel);
        for (int i = 0; i < count; ++i) {
          const int gear = wardrobe::travel[i];
          auto& slot = add (cell (cell (grid, 0, 1, rows), i, count),
                            item,
                            gear,
                            gear,
                            index == gear);
          if (gear == worn)
            slot.count = 0;
          else
            slot.ready = s.pocket (gear).action.finished;
        }
        for (int i = 0; i < int (s.m_stored.size ()); ++i) {
          const int id = s.m_stored[i];
          add (cell (cell (grid, 2, 1, rows), i, 4), item, id, id, index == id);
        }
        const auto extra = cell (grid, rows - 1, 1, rows);
        const int links = int (s.m_links.size ());
        for (int i = 0; i < links; ++i) {
          const int id = s.m_links[i];
          const auto target = s.pocket (id);
          add (cell (extra, i, links), link, id, id, index == id, target.word);
        }
        return;
      }

      const auto categories =
        [&] (std::initializer_list<std::pair<int, Pic>> list) {
          int n = 0;
          for (auto [id, pic] : list)
            add (
              cell (rail, n++, int (list.size ())), row, id, pic, id == index);
        };
      if (vehicle)
        categories ({ { 0, Pic::car },
                      { 1, Pic::palette },
                      { 2, Pic::meadow },
                      { 3, Pic::scan } });
      else {
        const bool face =
          index == 1 || index == 2 || (index >= 10 && index <= eyes_row);
        const bool body =
          index < 0 || index == 9 || (a.tailored () && index == 0);
        const int groups = a.tailored () ? 2 : 4;
        add (cell (feet, 0, groups),
             row,
             character_row,
             Pic::hiker + int (a.kind),
             body,
             "Who");
        if (!a.tailored ()) {
          add (cell (feet, 1, groups),
               row,
               4,
               Pic::shirt,
               !body && !face && index != album,
               "Clothes");
          add (cell (feet, 2, groups), row, 10, Pic::face, face, "Face");
        }
        add (cell (feet, groups - 1, groups),
             row,
             album,
             Pic::heart,
             index == album,
             "Saved");
        if (index == album)
          add (rail,
               save,
               0,
               saved ? Pic::heart : Pic::empty_heart,
               false,
               saved ? "Remove" : "Save");
        else if (body)
          categories ({ { character_row, Pic (Pic::hiker + int (a.kind)) },
                        { size_row, Pic::height },
                        { a.tailored () ? 0 : 9,
                          a.tailored () ? Pic::turn : Pic::build } });
        else if (face)
          categories ({ { 10, Pic::hair },
                        { 2, Pic::palette },
                        { 1, Pic::face },
                        { eyes_row, Pic::eye },
                        { 11, Pic::moustache },
                        { 12, Pic::glasses } });
        else
          categories ({ { 0, Pic::hanger },
                        { 3, Pic::cap },
                        { 4, Pic::shirt },
                        { 5, Pic::shorts },
                        { leather_row, Pic::boots },
                        { 6, Pic::bag },
                        { 8, Pic::scarf },
                        { 7, Pic::kerchief } });
      }

      heading = {
        grid.x, grid.y, grid.w, std::min (30.f * u::pt, grid.h * .18f)
      };
      grid.y += heading.h;
      grid.h -= heading.h;
      const auto option = [&] (int i,
                               int count,
                               int current,
                               int pic,
                               std::string caption = {}) -> Tile& {
        const int rows = count > 5 ? 2 : 1;
        return add (cell (grid, i, (count + rows - 1) / rows, rows),
                    choose,
                    i - current,
                    pic,
                    current == i,
                    std::move (caption));
      };
      const auto dyes =
        [&] (std::string_view name, auto span, std::size_t current, int pic) {
          title = name;
          for (int i = 0; i < int (span.size ()); ++i)
            option (i, int (span.size ()), int (current), pic).tint =
              span[i].colour;
        };
      const auto names = [&] (std::string_view name,
                              auto current,
                              std::initializer_list<const char*> captions) {
        title = name;
        int i = 0;
        for (const auto* caption : captions)
          option (i++, int (captions.size ()), int (current), -1, caption);
      };
      if (vehicle) {
        const auto& v = custom.vehicle;
        const auto& paint = v.active ();
        switch (index) {
        case 0:
          title = colours::vehicle_label (v.starting_vehicle);
          add (cell (grid, 0, 3), previous, -1, Pic::left).tint = { .14f,
                                                                    .26f,
                                                                    .24f };
          add (cell (grid, 1, 3), next, 1, Pic::car);
          add (cell (grid, 2, 3), next, 1, Pic::right).tint = { .14f,
                                                                .26f,
                                                                .24f };
          break;
        case 1:
          dyes ("Paint", colours::vehicle_paints (), paint.paint, -1);
          break;
        case 2:
          names ("Finish", paint.finish, { "Gloss", "Metallic", "Matte" });
          break;
        case 3:
          title = "Rims";
          for (int i = 0; i < int (rim_style_count); ++i)
            option (i, rim_style_count, int (paint.rims), Pic::scan).tint =
              colours::rim_swatch (RimStyle (i));
          break;
        }
        return;
      }
      switch (index) {
      case character_row: {
        title = "Character";
        constexpr const char* characters[] {
          "Hiker", "Gardener", "Santa", "Elf"
        };
        for (int i = 0; i < 4; ++i)
          option (i, 4, int (a.kind), Pic::hiker + i, characters[i]);
        break;
      }
      case size_row:
        names ("Size", a.size, { "1/8", "1/2", "1x", "2x", "5x", "10x" });
        break;
      case album: {
        const auto count = int (s.m_favourites.size ());
        title = "Saved   " + std::to_string (count) + " / 8";
        for (int i = 0; i < count; ++i) {
          const auto& fav = s.m_favourites[i];
          option (i,
                  count <= 4 ? count : 8,
                  fav == a ? i : -1,
                  Pic::hiker + int (fav.kind))
            .outfit = fav;
        }
        if (!count)
          add (grid, save, 0, Pic::plus).tint = { .66f, .32f, .22f };
        break;
      }
      case 0:
        if (a.tailored ())
          names ("View", s.m_look, { "Full", "Face", "Back" });
        else {
          title = a.preset == hiking ? "Outfits   Hiking" : "Outfits";
          for (int i = 0; i < int (look_count); ++i)
            option (i,
                    look_count,
                    int (a.preset),
                    Pic::fabric,
                    i == int (hiking) ? "Hiking" : "")
              .outfit = wardrobe_look (i);
        }
        break;
      case 1:
        dyes ("Skin", colours::skins (), a.skin, -1);
        break;
      case 2:
        dyes ("Hair colour", colours::hairs (), a.hair, Pic::hair);
        break;
      case 3:
        dyes ("Caps", colours::caps (), a.cap, Pic::hat);
        if (a.hairstyle != HairStyle::Cap)
          for (auto& t : tiles)
            if (t.command == choose)
              t.selected = false;
        break;
      case 4:
        dyes ("Shirts", colours::jackets (), a.jacket, Pic::fabric);
        break;
      case 5:
        dyes ("Shorts", colours::trousers (), a.trousers, Pic::denim);
        break;
      case 6:
        dyes ("Backpacks", colours::packs (), a.pack, Pic::canvas);
        break;
      case 7:
      case 8: {
        const bool cloak = index == 7;
        title = cloak ? "Cloaks" : "Scarves";
        constexpr DisplayColor thread[] { { .16f, .42f, .3f },
                                          { .82f, .28f, .15f },
                                          { .98f, .68f, .12f } };
        for (int i = 0; i < 4; ++i) {
          const int colour = cloak    ? i - 1
                             : i == 0 ? 1
                             : i == 1 ? 0
                             : i == 2 ? 2
                                      : -1;
          option (i,
                  4,
                  cloak ? int (a.cloak) : int (a.neckerchief),
                  colour < 0 ? Pic::none : Pic::kerchief)
            .tint =
            colour < 0 ? DisplayColor { .4f, .32f, .24f } : thread[colour];
        }
        break;
      }
      case 9:
        title = "Build";
        for (int i = 0; i < int (Physique::Count); ++i)
          option (i, int (Physique::Count), int (a.physique), Pic::builds + i);
        break;
      case 10:
        title = "Hair & hats";
        for (int i = 0; i < int (HairStyle::Count); ++i)
          option (
            i, int (HairStyle::Count), int (a.hairstyle), Pic::haircuts + i);
        break;
      case 11:
        title = "Facial hair";
        for (int i = 0; i < int (FacialHair::Count); ++i)
          option (
            i, int (FacialHair::Count), int (a.facial_hair), Pic::beards + i);
        break;
      case 12:
        title = "Glasses";
        option (0, 3, int (a.eyewear), Pic::none).tint = { .4f, .32f, .24f };
        option (1, 3, int (a.eyewear), Pic::glasses);
        option (2, 3, int (a.eyewear), Pic::shades);
        break;
      case eyes_row:
        dyes ("Eyes", colours::eyes (), a.eyes, Pic::eye);
        break;
      case leather_row:
        dyes ("Boots", colours::leathers (), a.leather, Pic::boot);
        break;
      }
    }
  };

  CustomizerScreen::Action
  CustomizerScreen::handle_pointer_button (platform::PointerButton button,
                                           bool down,
                                           points_t x,
                                           points_t y,
                                           points_t width,
                                           points_t height,
                                           PlayerCustomization& custom) {
    Action act;
    if (!m_open || button != platform::PointerButton::Primary)
      return act;
    act.consumed = true;
    if (snow_scene ()) {
      if (down)
        m_snow_time.reset ();
      m_press.reset ();
      return act;
    }
    const Panel p (*this, custom, width, height);
    m_hover = std::pair { x, y };
    if (down) {
      m_press = platform::CursorPosition { x, y };
      m_dragging = false;
      m_orbiting = p.stage.contains (x, y) && !p.hit (x, y);
      return act;
    }
    const auto start = std::exchange (m_press, std::nullopt);
    if (!start)
      return act;
    const auto* t = p.hit (start->x, start->y);
    auto& a = custom.avatar;
    const auto before = a;
    const auto select = [&] (Tab tab, int row) {
      act.tab_changed = m_tab != tab;
      m_tab = tab;
      m_row = row;
      m_look = Look::Outfit;
      m_orbit_yaw = {};
      m_orbit_pitch = .14f * u::rad;
    };
    if (!t) {
      if (m_orbiting && !m_dragging && p.stage.contains (x, y) &&
          (m_tab == Tab::Avatar || m_tab == Tab::Backpack) && !a.tailored () &&
          abs (x - p.stage.x - p.stage.w / 2) < p.stage.w * .27f) {
        if (m_tab == Tab::Avatar && m_detail > .5f * proportion[one])
          select (Tab::Avatar, y < p.stage.h * .22f ? 3 : eyes_row);
        else if (m_tab == Tab::Avatar && y > p.stage.h * .8f)
          select (Tab::Avatar, leather_row);
        else if (y > p.stage.h * .8f && m_pack &&
                 custom.vehicle.starting_vehicle == m_initial_vehicle)
          select (Tab::Backpack, wardrobe::boots);
        else if (m_tab == Tab::Avatar && y > p.stage.h * .14f &&
                 y < p.stage.h * .26f)
          select (Tab::Avatar, eyes_row);
        else
          select (Tab::Avatar,
                  y < p.stage.h * .3f                   ? 3
                  : y > p.stage.h * .57f                ? 5
                  : m_back_view > .5f * proportion[one] ? 6
                                                        : 4);
      }
      return act;
    }
    // A swipe off a button cancels it. Only things can be dropped on
    // the model; a passing finger can never start a fire or leave play.
    if (m_dragging ? !p.stage.contains (x, y) || (t->command != Panel::choose &&
                                                  t->command != Panel::item)
                   : p.hit (x, y) != t)
      return act;
    switch (t->command) {
    case Panel::dress:
      select (Tab::Avatar, t->value);
      break;
    case Panel::ride:
      select (Tab::Vehicle, t->value);
      break;
    case Panel::inventory:
      select (Tab::Backpack, t->value);
      break;
    case Panel::back:
      back_to_pack ();
      break;
    case Panel::card:
      m_card = t->value;
      if (m_tab == Tab::Letters)
        return handle_key (platform::Key::E, true, custom);
      break;
    case Panel::item:
    case Panel::row:
      select (m_tab, t->value);
      break;
    case Panel::choose:
      if (m_tab == Tab::Avatar && m_row == album)
        a = *t->outfit;
      else
        step_row (t->value, custom, act);
      break;
    case Panel::previous:
    case Panel::next:
      step_row (t->value, custom, act);
      break;
    case Panel::rotate:
      m_orbit_yaw += PI * u::rad;
      break;
    case Panel::shuffle:
      return handle_key (platform::Key::R, true, custom);
    case Panel::revert:
      a = m_undo.back ();
      m_undo.pop_back ();
      if (a.tailored ())
        select (Tab::Avatar, character_row);
      break;
    case Panel::save:
      if (!std::erase (m_favourites, a)) {
        if (m_favourites.size () == 8)
          m_favourites.erase (m_favourites.begin ());
        m_favourites.push_back (a);
      }
      break;
    case Panel::show_snow:
      m_snow_time = seconds_t {};
      break;
    case Panel::link:
      m_row = t->value;
      [[fallthrough]];
    case Panel::primary:
      return handle_key (platform::Key::E, true, custom);
    case Panel::done:
      act.finished = true;
      break;
    case Panel::inactive:
      break;
    }
    if (before != a) {
      act.avatar_changed = true;
      if (t->command != Panel::revert)
        remember (before);
    }
    return act;
  }

  void CustomizerScreen::handle_pointer_move (points_t x,
                                              points_t y,
                                              points_t dx,
                                              points_t dy) {
    if (!m_open)
      return;
    m_hover = std::pair { x, y };
    if (!m_press || !std::isfinite (points_value (dx)) ||
        !std::isfinite (points_value (dy)))
      return;
    if (abs (x - m_press->x) + abs (y - m_press->y) > 7.f * u::pt)
      m_dragging = true;
    if (!m_dragging || !m_orbiting)
      return;
    m_orbit_yaw -= (points_value (dx) * 0.0085f) * u::rad;
    m_orbit_pitch =
      std::clamp (m_orbit_pitch + (points_value (dy) * 0.0065f) * u::rad,
                  0.04f * u::rad,
                  0.58f * u::rad);
  }

  FrameCameraReading
  CustomizerScreen::camera (const GameSession& session,
                            const WorldGround& ground,
                            const PlayerCustomization& customization,
                            points_t width,
                            points_t height) const {
    const proportion_t blend = snow_scene () ? proportion_t {} : m_tab_blend;
    const proportion_t inv_blend = 1.0f * proportion[one] - blend;
    const position_t hiker_at = session.walker ().position ();
    auto avatar_focus = portrait_target (hiker_at);
    if (!(m_tab == Tab::Avatar && m_row == eyes_row) &&
        customization.avatar.dressed ().hairstyle == HairStyle::Yule)
      avatar_focus = at_height (
        plan (hiker_at),
        y_of (avatar_focus) + .13f * u::m * m_detail.numerical_value_in (one));
    const auto size = customization.avatar.scale ().numerical_value_in (one);
    avatar_focus = hiker_at + (avatar_focus - hiker_at) * size;
    const auto ride = customization.avatar
                        .vehicle_scale (customization.vehicle.starting_vehicle)
                        .numerical_value_in (one);
    const position_t normal_focus =
      position (position_value (m_vehicle_pos) * 0.78f +
                position_value (hiker_at) * 0.22f + Vec3 (0.0f, 1.15f, 0.0f));
    const position_t vehicle_focus =
      hiker_at + (normal_focus - hiker_at) * ride;
    position_t subject = position (
      position_value (avatar_focus) * inv_blend.numerical_value_in (one) +
      position_value (vehicle_focus) * blend.numerical_value_in (one));

    meters_t avatar_dist =
      2.87f * u::m - 1.89f * u::m * m_detail.numerical_value_in (one);
    if (m_tab == Tab::Avatar && m_row == eyes_row)
      avatar_dist -= .31f * u::m * m_detail.numerical_value_in (one);
    // Keep the boots and the near bumper inside the uncovered part
    // of the view when the control panel takes up half a phone screen.
    const auto stage = wardrobe::Layout (width, height).stage;
    const points_t h = std::max (1.f * u::pt, height);
    const auto fit = scalar_value (h / std::max (1.f * u::pt, stage.w));
    const auto vertical = scalar_value (h / std::max (1.f * u::pt, stage.h));
    if (m_tab == Tab::Backpack && m_row == wardrobe::rod)
      avatar_dist = 4.95f * u::m;
    else if (m_tab == Tab::Backpack && m_row == wardrobe::pogo)
      avatar_dist = 3.45f * u::m;
    else if ((m_tab == Tab::Backpack && m_row == wardrobe::skis) ||
             (m_previous_walker.runners.skiing () &&
              m_detail < .1f * proportion[one]))
      avatar_dist = 3.85f * u::m;
    avatar_dist *= std::max (vertical, fit * .61f);
    const meters_t veh_dist =
      vehicle_showcase_distance (customization.vehicle.starting_vehicle) *
      std::max (1.43f * fit, 1.14f * vertical);
    radians_t yaw = m_orbit_yaw;
    radians_t pitch = m_orbit_pitch;
    if (m_snow_time) {
      // Descend in an arc, then push in as Santa lowers his arms.
      const auto glide = [] (seconds_t elapsed, seconds_t duration) {
        const auto x =
          std::clamp ((elapsed / duration).numerical_value_in (one), 0.f, 1.f);
        return x * x * (3.f - 2.f * x);
      };
      const auto arc = glide (*m_snow_time, 4.f * u::s);
      const auto close = glide (*m_snow_time - 5.1f * u::s, 2.4f * u::s);
      yaw = (-.72f + 1.08f * arc - .44f * close) * u::rad;
      pitch = (.24f - .31f * arc + .12f * close) * u::rad;
      avatar_dist = (4.1f - .42f * arc - 2.37f * close) * u::m;
      const auto rise = (1.f + .59f * close) * size * u::m;
      subject = at_height (plan (hiker_at), y_of (hiker_at) + rise);
    }
    const meters_t dist =
      avatar_dist * size * inv_blend.numerical_value_in (one) +
      veh_dist * ride * blend.numerical_value_in (one);

    const direction_t orbit_dir = rotate_y (m_showcase_fwd, yaw);
    const direction_t away =
      unit_direction (direction_value (orbit_dir) * libm::cos (pitch) +
                      Vec3 (0.0f, libm::sin (pitch), 0.0f));

    // For the 46 degree vertical lens, each half frame is tan(23°)
    // times the distance to the subject. Centre on the remaining view.
    const direction_t cam_right =
      unit_direction (cross (Vec3 (0, 1, 0), direction_value (orbit_dir)));
    const meters_t half = (snow_scene () ? meters_t {} : dist) *
                          libm::tan (23.f * PI / 180.f * u::rad);
    const auto cam_up = unit_direction (
      cross (direction_value (away), direction_value (cam_right)));
    const position_t target =
      subject -
      as_move (along (cam_right, half * scalar_value (stage.x / h)) +
               along (cam_up, half * scalar_value ((h - stage.h) / h)));
    position_t eye =
      target + quantity_cast<isq::position_vector> (along (away, dist));

    const meters_t ground_eye =
      terrain::surface_elevation_value (ground.elevation (plan (eye))) * u::m;
    const meters_t eye_y =
      std::max (static_cast<float> (position_value (eye)[1]) * u::m,
                ground_eye + 0.55f * std::min (1.f, size) * u::m);
    eye = at_height (plan (eye), eye_y);

    const displacement_t look = quantity_cast<isq::displacement> (target - eye);
    const direction_t forward = look.magnitude () > 1e-4f * u::m
                                  ? direction_of (look)
                                  : unit_direction (-direction_value (away));
    const direction_t up = std::abs (direction_value (forward)[1]) < 0.99f
                             ? unit_direction (Vec3 (0, 1, 0))
                             : unit_direction (Vec3 (0, 0, 1));
    return {
      .position = eye,
      .forward = forward,
      .view = Mat4::look_at (
        position_value (eye), position_value (target), direction_value (up)),
      .field_of_view = 46.0f * u::deg,
    };
  }

  void CustomizerScreen::draw_presents (render::DrawList& dl,
                                        scale_factor_t scale,
                                        const WorldGround& ground) const {
    if (!m_snow_time)
      return;
    constexpr DisplayColor papers[] = { { .03f, .57f, .36f },
                                        { .93f, .04f, .12f },
                                        { .15f, .44f, .88f } };
    const auto size = scale.numerical_value_in (one);
    const auto side = rotate_y (m_showcase_fwd, .5f * PI * u::rad);
    dl.lit (true);
    dl.fogged (true);
    for (int sign : { -1, 1 }) {
      const auto site =
        plan (m_hiker_pos + quantity_cast<isq::position_vector> (
                              along (side, 1.15f * sign * size * u::m) -
                              along (m_showcase_fwd, .74f * size * u::m)));
      draw_snowman (dl,
                    ground.on_ground (site),
                    rotate_y (m_showcase_fwd, -.45f * sign * u::rad),
                    .82f * scale,
                    papers[sign > 0]);
    }
    for (int i = 0; i < 6; ++i) {
      const auto t = seconds_value (*m_snow_time) - 1.65f - .17f * i;
      if (t <= 0.f)
        continue;
      const auto sign = i % 2 ? 1.f : -1.f;
      const auto pair = i / 2;
      const auto x = sign * (.65f + .44f * pair) * size * u::m;
      const auto z = (.68f - .32f * pair) * size * u::m;
      const auto site =
        plan (m_hiker_pos + quantity_cast<isq::position_vector> (
                              along (side, x) + along (m_showcase_fwd, z)));
      const auto phase = std::clamp (t / 2.4f, 0.f, 1.f);
      const auto edge =
        (.32f + .06f * pair) * std::min (1.f, t * 3.f) * size * u::m;
      const auto arc = 4.f * phase * (1.f - phase);
      const auto bounce = std::clamp ((t - 2.4f) / .32f, 0.f, 1.f);
      const auto lift =
        ((1.38f + .16f * pair) * arc + .48f * bounce * (1.f - bounce)) * size *
        u::m;
      dl.push ();
      dl.translate (ground.on_ground (site, edge * .5f + lift));
      dl.rotate ((.4f * i + sign * 2.f * PI * phase) * u::rad, 0, 1, 0);
      dl.rotate (sign * arc * .35f * u::rad, 0, 0, 1);
      dl.color (papers[i % 3]);
      dl.cube (edge);
      dl.color (1.f, .77f, .18f);
      for (int ribbon = 0; ribbon < 2; ++ribbon) {
        dl.rotate (.5f * PI * u::rad, 0, 1, 0);
        dl.push ();
        dl.scale (.16f, 1.02f, 1.02f);
        dl.cube (edge);
        dl.pop ();
      }
      for (int loop : { -1, 1 }) {
        dl.push ();
        dl.translate (
          displacement (Vec3 (.13f * loop, .6f, 0) * meters_value (edge)));
        dl.rotate (loop * .41f * u::rad, 0, 0, 1);
        dl.scale (1.7f, .8f, 1.f);
        dl.sphere (.1f * edge, 12, 8);
        dl.pop ();
      }
      dl.pop ();
    }
  }

  void CustomizerScreen::draw (const Hud& hud,
                               render::DrawList& dl,
                               render::TextList& text,
                               points_t width,
                               points_t height,
                               const PlayerCustomization& customization) const {
    if (!m_open || !hud.font () || !std::isfinite (points_value (width)) ||
        !std::isfinite (points_value (height)) || width <= 0.0f * u::pt ||
        height <= 0.0f * u::pt)
      return;

    const DisplayColor panel_bg (0.045f, 0.060f, 0.078f);
    const DisplayColor ivory (0.96f, 0.96f, 0.94f);
    const render::ui::Overlay overlay (dl);

    if (m_snow_time) {
      const auto t = seconds_value (*m_snow_time);
      const auto storm = std::clamp ((t - 1.6f) * 1.3f, 0.f, 1.f);
      const auto fade = std::clamp (std::min (t, 8.f - t) * 2.f, 0.f, 1.f);
      const auto w = points_value (width);
      const auto h = points_value (height);
      fill_rect (dl,
                 { {}, {}, width, height },
                 { .08f, .22f, .44f },
                 (.13f + .12f * storm) * opacity[one]);
      // Repeat the same snow field each frame. Near flakes fall faster
      // and the gust rolls across the lens as the hands rise.
      std::uint32_t seed = 1225;
      const auto rand01 = [&] {
        return next_share (seed).numerical_value_in (one);
      };
      dl.begin (render::Prim::Quads);
      for (int i = 0; i < 1200; ++i) {
        const auto z = rand01 ();
        const auto speed = .06f + .23f * z * z;
        const auto spin = (t * 1.6f + rand01 () * 6.28f) * u::rad;
        const auto drift = .19f * libm::sin (spin);
        const auto x =
          w *
          std::fmod (
            1.f + rand01 () + speed * (t * .36f + drift + .86f * storm), 1.f);
        const auto y = h * std::fmod (rand01 () + speed * t, 1.f);
        const auto r = h * (.0011f + .004f * z * z * z);
        const auto alpha = (i < 140 ? 1.f : storm) * (.38f + .56f * z);
        // The closest crystals tumble across the lens. Fork each
        // of the six arms and let a few catch a glint of warm light.
        if (z > .96f) {
          const auto radius = r * (2.f + 45.f * (z - .96f));
          const auto glint = std::pow (std::abs (libm::cos (spin)), 12.f);
          dl.color (1.f,
                    .99f - .11f * glint,
                    1.f - .46f * glint,
                    alpha * (.55f + .45f * glint));
          for (int arm = 0; arm < 6; ++arm) {
            const auto angle = spin + (arm * PI / 3.f) * u::rad;
            const auto dx = radius * libm::cos (angle);
            const auto dy = radius * libm::sin (angle);
            const auto vertex = [&] (proportion_t a, proportion_t b) {
              const auto u = a.numerical_value_in (one);
              const auto v = b.numerical_value_in (one);
              dl.vertex (x + dx * u - dy * v, y + dy * u + dx * v);
            };
            constexpr auto part = proportion[one];
            vertex (0.f * part, -.07f * part);
            vertex (1.f * part, -.04f * part);
            vertex (1.f * part, .04f * part);
            vertex (0.f * part, .07f * part);
            for (int sign : { -1, 1 }) {
              vertex (.49f * part, 0.f * part);
              vertex (.73f * part, sign * .25f * part);
              vertex (.83f * part, sign * .25f * part);
              vertex (.63f * part, 0.f * part);
            }
          }
          continue;
        }
        dl.color (.92f, .98f, 1.f, alpha);
        dl.vertex (x - r, y);
        dl.vertex (x, y - r);
        dl.vertex (x + r, y);
        dl.vertex (x, y + r);
      }
      dl.end ();
      const auto bar = .073f * height;
      for (auto y : { points_t {}, height - bar })
        fill_rect (dl, { {}, y, width, bar }, panel_bg, 1.f * opacity[one]);
      if (t > 5.1f)
        hud.draw_shaded (
          text,
          width * .5f,
          height * .976f,
          "Merry Christmas!",
          ui_style (.045f * height,
                    ivory,
                    std::min (1.f, (t - 5.1f) * 2.f) * opacity[one],
                    .065f * scale_factor[one]),
          render::TextAlign::Center);
      fill_rect (
        dl, { {}, {}, width, height }, panel_bg, (1.f - fade) * opacity[one]);
      return;
    }

    using namespace wardrobe;
    using render::ui::fill_circle;
    using render::ui::fill_rounded_rect;
    const Panel p (*this, customization, width, height);
    constexpr DisplayColor ink { .08f, .18f, .17f }, pine { .13f, .29f, .26f },
      brass { 1.f, .8f, .42f }, cream { 1.f, .94f, .82f }, white { 1, 1, 1 },
      mint { .57f, .93f, .75f };
    constexpr auto solid = 1.f * opacity[one];
    const auto inset = [] (Rect r, points_t a) -> Rect {
      return { r.x + a, r.y + a, r.w - 2 * a, r.h - 2 * a };
    };
    const auto label = [&] (std::string_view word,
                            points_t x,
                            points_t y,
                            points_t size,
                            points_t span,
                            DisplayColor colour) {
      auto style = ui_style (size, colour, solid);
      const points_t length = hud.font ()->measure (word, style) * u::pt;
      if (length > span)
        size *= scalar_value (span / length);
      hud.font ()->draw (text,
                         points_value (x),
                         points_value (y + .34f * size),
                         word,
                         ui_style (size, colour, solid),
                         render::TextAlign::Center);
    };
    const auto image = [&] (int pic,
                            points_t x,
                            points_t y,
                            points_t span,
                            DisplayColor tint,
                            opacity_t alpha = 1.f * opacity[one]) {
      if (pic < 0) {
        fill_circle (dl, x, y, span * .41f, tint, alpha);
        return;
      }
      if (pic == wardrobe::eye) {
        fill_circle (dl, x, y, span * .42f, ink, alpha);
        fill_circle (dl, x, y, span * .38f, { 1, 1, 1 }, alpha);
        fill_circle (dl,
                     x,
                     y,
                     span * .29f,
                     tint == DisplayColor (1, 1, 1) ? pine : tint,
                     alpha);
        fill_circle (dl, x, y, span * .145f, ink, alpha);
        fill_circle (dl,
                     x - span * .087f,
                     y - span * .12f,
                     span * .075f,
                     { 1, 1, 1 },
                     alpha);
        return;
      }
      if (pic >= wardrobe::nearby) {
        const auto& offer = m_pack->actions[pic - wardrobe::nearby];
        fill_circle (dl, x, y, span * .47f, pine, solid);
        hud.draw_action (text, camp_icon (offer), x, y, span * .64f, cream);
        return;
      }
      hud.draw_picture (dl, pic, x, y, span, tint, alpha);
    };
    const points_t radius = p.gap * 2;
    fill_rounded_rect (dl, p.panel, radius, ink, solid);
    fill_rounded_rect (
      dl, inset (p.panel, 4.f * u::pt), radius - 3.f * u::pt, pine, solid);
    const auto seam = inset (p.panel, p.gap * .75f);
    for (points_t x = radius; x < seam.w - radius; x += 8.f * u::pt)
      for (points_t y : { seam.y, seam.y + seam.h })
        fill_rect (dl,
                   { seam.x + x, y, 4.f * u::pt, 1.f * u::pt },
                   cream,
                   .58f * opacity[one]);
    for (points_t y = radius; y < seam.h - radius; y += 8.f * u::pt)
      for (points_t x : { seam.x, seam.x + seam.w })
        fill_rect (dl,
                   { x, seam.y + y, 1.f * u::pt, 4.f * u::pt },
                   cream,
                   .58f * opacity[one]);
    fill_rounded_rect (dl, p.tabs, p.tabs.h / 2, ink, solid);
    fill_rounded_rect (dl, p.paper, p.gap, cream, solid);
    if (!p.title.empty ()) {
      const auto& h = p.heading;
      label (p.title,
             h.x + h.w / 2,
             h.y + h.h / 2,
             std::min (24.f * u::pt, h.h * .78f),
             h.w * .9f,
             ink);
    }
    const auto* drag =
      m_press && m_dragging ? p.hit (m_press->x, m_press->y) : nullptr;
    for (const auto& t : p.tiles) {
      const auto r = inset (t.rect, 2.f * u::pt);
      const points_t x = r.x + r.w / 2;
      const auto caption_height = t.outfit && !t.caption.empty ()
                                    ? std::min (16.f * u::pt, r.h * .24f)
                                    : points_t {};
      const points_t y = r.y + (r.h - caption_height) / 2;
      const points_t span = std::min (r.w, r.h - caption_height);
      const bool corner = p.stage.contains (x, y);
      const bool paper = p.paper.contains (x, y);
      const bool tab = p.tabs.contains (x, y);
      const bool done = t.command == Panel::done;
      const bool hover = m_hover &&
                         t.rect.contains (m_hover->first, m_hover->second) &&
                         t.command != Panel::inactive;
      const points_t trim =
        tab ? r.h / 2 : std::min (span * .25f, 15.f * u::pt);
      if (corner) {
        fill_circle (dl, x, y, span / 2, hover ? white : brass, solid);
        fill_circle (
          dl, x, y, span / 2 - 2.f * u::pt, hover ? pine : ink, solid);
        if (done && t.picture < 0) {
          dl.color (cream);
          const auto d = span * .18f;
          for (int sign : { -1, 1 })
            dl.line (points_value (x - d),
                     points_value (y - d * sign),
                     points_value (x + d),
                     points_value (y + d * sign),
                     3.f);
          continue;
        }
      } else if (t.command == Panel::inactive && p.feet.contains (x, y) &&
                 t.value != t.picture) {
        image (t.value, x - span * 1.8f, y, span * .78f, white);
        image (Picture::right, x - span * 1.1f, y, span * .42f, cream);
        image (t.picture, x - span * .4f, y, span * .78f, white);
        label (t.caption,
               x + span * 1.08f,
               y,
               std::min (22.f * u::pt, span * .38f),
               span * 2.f,
               cream);
        continue;
      } else if (t.selected || done) {
        fill_rounded_rect (dl,
                           r,
                           trim,
                           paper  ? DisplayColor { .62f, .36f, .17f }
                           : done ? mint
                                  : cream,
                           solid);
        fill_rounded_rect (dl,
                           inset (r, 2.f * u::pt),
                           trim - 2.f * u::pt,
                           done ? DisplayColor { .14f, .48f, .36f } : brass,
                           solid);
      } else if (t.command != Panel::inactive && (!tab || hover)) {
        fill_rounded_rect (dl,
                           r,
                           trim,
                           paper ? DisplayColor { .85f, .75f, .6f } : ink,
                           hover ? solid : .48f * opacity[one]);
        if (paper)
          fill_rounded_rect (dl,
                             inset (r, 1.f * u::pt),
                             trim - 1.f * u::pt,
                             hover ? white : DisplayColor { 1, .97f, .9f },
                             solid);
      }
      const auto colour = (paper || t.selected) && !done ? ink : cream;
      const auto tint =
        t.selected && !paper && t.tint == white &&
            (t.command == Panel::row || t.command == Panel::dress) &&
            t.picture >= Picture::height
          ? ink
          : t.tint;
      if (t.outfit) {
        const auto& a = *t.outfit;
        if (caption_height > points_t {})
          label (t.caption,
                 x,
                 r.y + r.h - caption_height * .6f,
                 caption_height * .82f,
                 r.w * .92f,
                 colour);
        if (a.tailored ())
          image (t.picture, x, y, span * .84f, white);
        else {
          namespace palette = customization_palettes;
          image (denim,
                 x,
                 y + span * .29f,
                 span * .41f,
                 palette::trousers ()[a.trousers].colour);
          image (fabric,
                 x,
                 y + span * .035f,
                 span * .55f,
                 palette::jackets ()[a.jacket].colour);
          // The haircut samples have a fixed face. Dress a tiny paper
          // doll instead so a saved look keeps its own colours and glasses.
          const auto head = y - span * .26f;
          const auto hair_colour = palette::hairs ()[a.hair].colour;
          if (a.neckerchief != Neckerchief::None)
            image (kerchief,
                   x,
                   y - span * .09f,
                   span * .24f,
                   a.paint_for ("kerchief", white));
          if (a.hairstyle == HairStyle::Tied)
            fill_circle (dl,
                         x - span * .07f,
                         head - span * .16f,
                         span * .073f,
                         hair_colour,
                         solid);
          fill_circle (dl, x, head, span * .143f, hair_colour, solid);
          fill_circle (
            dl, x, head, span * .125f, palette::skins ()[a.skin].colour, solid);
          if (a.hairstyle == HairStyle::Cap)
            image (hat,
                   x,
                   head - span * .1f,
                   span * .34f,
                   palette::caps ()[a.cap].colour);
          else if (a.hairstyle == HairStyle::Yule) {
            fill_circle (dl,
                         x,
                         head - span * .105f,
                         span * .12f,
                         { .93f, .1f, .12f },
                         solid);
            fill_rounded_rect (
              dl,
              { x - span * .15f, head - span * .10f, span * .3f, span * .06f },
              span * .03f,
              white,
              solid);
          } else
            image (
              Picture::hair, x, head - span * .086f, span * .29f, hair_colour);
          if (a.eyewear != Eyewear::Shades)
            for (int side : { -1, 1 })
              fill_circle (dl,
                           x + side * span * .05f,
                           head + span * .01f,
                           span * .014f,
                           ink,
                           solid);
          if (a.eyewear != Eyewear::None)
            image (a.eyewear == Eyewear::Shades ? shades : glasses,
                   x,
                   head + span * .01f,
                   span * .27f,
                   white);
          if (a.facial_hair == FacialHair::Moustache)
            image (moustache, x, head + span * .079f, span * .16f, white);
          else if (a.facial_hair != FacialHair::Shaven) {
            const auto half =
              span * (a.facial_hair == FacialHair::Beard ? .11f : .05f);
            fill_rounded_rect (
              dl,
              { x - half, head + span * .06f, 2 * half, span * .09f },
              span * .043f,
              hair_colour,
              solid);
          }
        }
      } else if (t.command == Panel::card && m_tab == Tab::Letters) {
        const auto size = std::min (20.f * u::pt, span * .17f);
        const auto art = span - size * 1.85f;
        const auto cy = y - size * .6f;
        image (t.picture, x, cy, art, white);
        if (t.value == int (Letter::postcard)) {
          // The red-tipped fingerpost on the road, in miniature.
          const auto unit = art / 100;
          const auto pole = x + 21 * unit;
          fill_rect (dl,
                     { pole - 4 * unit, cy - 36 * unit, 8 * unit, 72 * unit },
                     ink,
                     solid);
          fill_rect (dl,
                     { pole - 2 * unit, cy - 34 * unit, 4 * unit, 68 * unit },
                     { .69f, .45f, .27f },
                     solid);
          for (int side : { -1, 1 }) {
            const auto at = cy - (side < 0 ? 20 : 0) * unit;
            const auto sign = pole + side * 6 * unit;
            fill_rect (
              dl,
              { sign - 21 * unit, at - 8 * unit, 42 * unit, 16 * unit },
              ink,
              solid);
            fill_rect (
              dl,
              { sign - 19 * unit, at - 6 * unit, 38 * unit, 12 * unit },
              cream,
              solid);
            dl.color ({ .78f, .17f, .1f });
            dl.begin (render::Prim::Triangles);
            for (int j : { -1, 0, 1 })
              dl.vertex (points_value (sign + side * (j ? 15 : 26) * unit),
                         points_value (at + 8 * j * unit));
            dl.end ();
          }
        }
        if ((*m_pack->letters)[t.value].carried)
          image (bag, r.x + art * .22f, r.y + art * .24f, art * .4f, white);
        label (t.caption, x, y + r.h / 2 - size * .9f, size, r.w * .88f, ink);
      } else if (t.command == Panel::card && m_tab == Tab::Basket) {
        const auto& held = m_pack->items[t.value];
        if (held.plate >= 0 && hud.guide ())
          FieldGuide::draw (dl,
                            *hud.guide (),
                            held.plate,
                            x,
                            y,
                            std::min (r.w, 1.8f * r.h) * .89f,
                            solid);
        else
          image (t.picture, x, y, span * .85f, white);
      } else if (m_tab == Tab::Market && t.command == Panel::item) {
        image (t.picture,
               x,
               y - r.h * .12f,
               span * .88f,
               white,
               t.count < 0 ? .42f * opacity[one] : solid);
        const auto b = std::min (span * .22f, 18.f * u::pt);
        fill_circle (dl, x, y + r.h * .29f, b, ink, solid);
        fill_circle (dl, x, y + r.h * .29f, b - 1.5f * u::pt, brass, solid);
        label (t.caption, x, y + r.h * .29f, b * 1.14f, b * 1.6f, ink);
      } else if (t.caption.empty ()) {
        image (t.picture,
               x,
               y,
               span * (corner ? .57f : .87f),
               tint,
               t.count == -2 && !t.selected ? .38f * opacity[one] : solid);
      } else if (t.picture < 0) {
        label (t.caption,
               x,
               y,
               std::min (21.f * u::pt, span * .41f),
               r.w * .9f,
               colour);
      } else if (r.w >= r.h * 1.37f || done) {
        const bool group = t.command == Panel::row || t.command == Panel::link;
        const points_t size =
          std::min ((group ? 17.f : 22.f) * u::pt, r.h * .37f);
        const points_t icon = r.h * (done    ? .44f
                                     : group ? .53f
                                     : tab   ? .57f
                                             : .72f);
        const points_t room = std::min (
          r.w - icon - (tab ? 15.f : 8.f) * u::pt,
          hud.font ()->measure (t.caption, ui_style (size, colour, solid)) *
            u::pt);
        image (t.picture, x - room / 2 - 2.f * u::pt, y, icon, tint);
        label (t.caption, x + icon / 2 + 2.f * u::pt, y, size, room, colour);
      } else {
        const points_t size = std::min (19.f * u::pt, r.h * .30f);
        image (t.picture,
               x,
               y - size * .56f,
               std::min (span * .88f, r.h - size * 1.32f),
               tint);
        label (
          t.caption, x, y + r.h / 2 - size * .72f, size, r.w * .94f, colour);
      }
      if (t.ready && !t.selected) {
        const auto b = std::clamp (span * .14f, 7.f * u::pt, 12.f * u::pt);
        const auto bx = r.x + r.w - b;
        const auto by = r.y + b;
        fill_circle (dl, bx, by, b, ink, solid);
        fill_circle (dl, bx, by, b - 1.5f * u::pt, brass, solid);
        image (play, bx, by, b * 1.37f, ink);
      }
      if ((t.selected && t.command == Panel::choose) || t.count >= 0) {
        const points_t b = std::clamp (span * .15f, 8.f * u::pt, 13.f * u::pt);
        const points_t bx = r.x + r.w - b;
        const points_t by = t.caption.empty () ? r.y + r.h - b : r.y + b;
        fill_circle (dl, bx, by, b, ink, solid);
        fill_circle (dl, bx, by, b - 1.5f * u::pt, mint, solid);
        if (t.count > 0)
          label (std::to_string (t.count), bx, by, b * 1.2f, b * 1.6f, ink);
        else
          image (Picture::tick, bx, by, b * 1.32f, ink);
      }
    }
    if (drag && m_hover &&
        (drag->command == Panel::choose || drag->command == Panel::item))
      image (drag->picture,
             m_hover->first,
             m_hover->second - p.button / 2,
             p.button * 1.3f,
             drag->tint);
  }
}
