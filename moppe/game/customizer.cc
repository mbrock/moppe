#include <moppe/game/cairn.hh>
#include <moppe/game/customizer.hh>

#include <moppe/game/fleet_scale.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/hud.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/platform/input.hh>
#include <moppe/render/panels.hh>
#include <moppe/shared/random.hh>
#include <moppe/spatial/geometry.hh>

#include <algorithm>
#include <cmath>
#include <string>

namespace moppe::game {
  namespace {
    using Rect = render::ScreenRect;

    constexpr int avatar_rows = 13;
    constexpr const char* seasonal_looks[] = {
      "Spring Bloom", "Summer Sun", "Autumn Pine", "Winter Gold"
    };
    constexpr auto look_count = outfit_count + std::size (seasonal_looks);
    // Keep the existing outfit and swatch rows stable. The character
    // selector has its own row above the hiker wardrobe.
    constexpr int character_row = -2;
    constexpr int size_row = -1;

    struct PanelLayout {
      Rect panel;
      bool header = true;
      // In shorter windows put labels alongside the controls.
      points_t label_width {};
      points_t control_top {};
      Rect tab_avatar;
      Rect tab_vehicle;
      points_t content_x = 0.0f * u::pt;
      points_t content_w = 0.0f * u::pt;
      points_t rows_top = 0.0f * u::pt;
      points_t row_step = 0.0f * u::pt;
      Rect btn_randomize;
      Rect btn_start;
    };

    PanelLayout compute_layout (points_t width,
                                points_t height,
                                CustomizerScreen::Tab tab,
                                bool gardener = false) noexcept {
      PanelLayout l;
      l.header = height >= 455.0f * u::pt;
      const bool compact = height < 694.0f * u::pt;
      const points_t margin = (compact ? 12.0f : 24.0f) * u::pt;
      const points_t panel_w =
        std::clamp (width * 0.30f, 290.0f * u::pt, 360.0f * u::pt);
      const points_t ideal_h =
        (tab == CustomizerScreen::Tab::Avatar ? 736.0f : 444.0f) * u::pt;
      const points_t max_h = std::max (280.0f * u::pt, height - 2.4f * margin);
      const auto full_h = std::min (ideal_h, max_h);
      const bool tailored = gardener && tab == CustomizerScreen::Tab::Avatar;
      const auto panel_h = tailored ? std::min (full_h, 320.f * u::pt) : full_h;
      const points_t panel_y = std::max (margin, 0.5f * (height - full_h));

      l.panel = { margin, panel_y, panel_w, panel_h };
      const points_t pad = (compact ? 12.0f : 18.0f) * u::pt;
      l.content_x = l.panel.x + pad;
      l.content_w = l.panel.w - 2.0f * pad;

      const points_t tab_y = l.panel.y + (l.header ? 58.0f * u::pt : pad);
      const points_t tab_h = (compact ? 26.0f : 30.0f) * u::pt;
      const points_t tab_gap = 6.0f * u::pt;
      const points_t half_w = 0.5f * (l.content_w - tab_gap);
      l.tab_avatar = { l.content_x, tab_y, half_w, tab_h };
      l.tab_vehicle = { l.content_x + half_w + tab_gap, tab_y, half_w, tab_h };

      const points_t btn_h = (compact ? 30.0f : 36.0f) * u::pt;
      const points_t btn_y = l.panel.y + l.panel.h - pad - btn_h;
      const points_t rand_w = std::min (112.0f * u::pt, l.content_w * 0.36f);
      const points_t btn_gap = 8.0f * u::pt;
      l.btn_randomize = { l.content_x, btn_y, rand_w, btn_h };
      l.btn_start = { l.content_x + rand_w + btn_gap,
                      btn_y,
                      l.content_w - rand_w - btn_gap,
                      btn_h };

      l.rows_top = tab_y + tab_h + (compact ? 7.0f : 16.0f) * u::pt;
      const points_t rows_avail = std::max (
        120.0f * u::pt, btn_y - l.rows_top - (compact ? 6.0f : 12.0f) * u::pt);
      const int count = tailored ? 3
                        : (tab == CustomizerScreen::Tab::Avatar)
                          ? avatar_rows + 2
                          : 4;
      l.row_step = rows_avail / static_cast<float> (count);
      if (tab == CustomizerScreen::Tab::Avatar)
        l.rows_top += 2.f * l.row_step;
      if (compact && tab == CustomizerScreen::Tab::Avatar) {
        l.label_width = 88.0f * u::pt;
        l.control_top =
          std::max (2.0f * u::pt, (l.row_step - 28.0f * u::pt) * .5f);
      } else {
        l.control_top = 16.0f * u::pt;
      }
      return l;
    }

    Rect stepper_left_rect (const PanelLayout& l, int row) noexcept {
      const points_t y = l.rows_top + static_cast<float> (row) * l.row_step;
      const points_t h =
        std::min (28.0f * u::pt, l.row_step - l.control_top - 2.0f * u::pt);
      return {
        l.content_x + l.label_width, y + l.control_top, 28.0f * u::pt, h
      };
    }

    Rect stepper_right_rect (const PanelLayout& l, int row) noexcept {
      Rect r = stepper_left_rect (l, row);
      r.x = l.content_x + l.content_w - r.w;
      return r;
    }

    Rect swatch_rect (const PanelLayout& l,
                      int row,
                      std::size_t idx,
                      std::size_t count) noexcept {
      const points_t y = l.rows_top + static_cast<float> (row) * l.row_step;
      const points_t gap = 4.0f * u::pt;
      const points_t total_gap =
        static_cast<float> (count > 1 ? count - 1 : 0) * gap;
      const points_t sw =
        std::min (28.0f * u::pt,
                  (l.content_w - l.label_width - total_gap) /
                    static_cast<float> (std::max<std::size_t> (1, count)));
      const points_t sh =
        std::min (24.0f * u::pt, l.row_step - l.control_top - 4.0f * u::pt);
      return { l.content_x + l.label_width +
                 static_cast<float> (idx) * (sw + gap),
               y + l.control_top,
               sw,
               sh };
    }

    Rect
    finish_pill_rect (const PanelLayout& l, int row, std::size_t idx) noexcept {
      const points_t y = l.rows_top + static_cast<float> (row) * l.row_step;
      const points_t gap = 6.0f * u::pt;
      const points_t pw = (l.content_w - 2.0f * gap) / 3.0f;
      const points_t ph =
        std::clamp (l.row_step - 24.0f * u::pt, 24.0f * u::pt, 30.0f * u::pt);
      return { l.content_x + static_cast<float> (idx) * (pw + gap),
               y + 18.0f * u::pt,
               pw,
               ph };
    }

    using render::ui::fill_rect;

    void stroke_rect (render::DrawList& dl,
                      const Rect& r,
                      points_t thickness,
                      DisplayColor c,
                      opacity_t alpha) {
      dl.color (c, alpha.numerical_value_in (one));
      render::ui::border (dl, r.bounds (), thickness);
    }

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
                                Tab initial_tab) {
    m_open = true;
    m_startup = startup;
    m_badges = session.badges ();
    if (!session.unlocked (customization.vehicle.starting_vehicle))
      customization.vehicle.starting_vehicle = Machine::bike;
    m_tab = initial_tab;
    m_row = initial_tab == Tab::Avatar ? character_row : 0;
    m_look = Look::Outfit;
    m_tab_blend = (initial_tab == Tab::Vehicle ? 1.0f : 0.0f) * proportion[one];
    m_orbit_yaw = 0.0f * u::rad;
    m_detail = {};
    m_back_view = {};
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
      m_tab == Tab::Avatar && (m_row == 1 || m_row == 2 || m_row == 3 ||
                               m_row >= 10 || m_look == Look::Portrait);
    const bool cloak =
      m_tab == Tab::Avatar && (m_row == 7 || m_look == Look::Back);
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

  void
  CustomizerScreen::stage_preview (FrameView& frame,
                                   const AvatarCustomization& style,
                                   const WorldGround& ground) const noexcept {
    frame.actors.preview_time = m_preview_time;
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
    const meters_t height =
      .92f * u::m + .61f * u::m * m_detail.numerical_value_in (one);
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
          const auto season = static_cast<Season> (next - outfit_count);
          auto look = AvatarCustomization::for_season (season);
          // The outfit row dresses the hiker. Santa has his own entry.
          look.kind = AvatarKind::Hiker;
          look.size = a.size;
          look.skin = a.skin;
          look.hair = a.hair;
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
    if (m_tab == Tab::Avatar && key == Key::G) {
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
      return act;
    }
    if (key == Key::A || key == Key::Left) {
      step_row (-1, customization, act);
      return act;
    }
    if (key == Key::D || key == Key::Right) {
      step_row (1, customization, act);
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
        customization.avatar.randomize (m_rng);
        act.avatar_changed = true;
      } else {
        customization.vehicle.randomize (m_rng);
        act.vehicle_changed = true;
      }
      return act;
    }
    if (key == Key::Enter || key == Key::Space || key == Key::Escape ||
        (!m_startup && key == Key::Y)) {
      act.finished = true;
      return act;
    }
    return act;
  }

  CustomizerScreen::Action
  CustomizerScreen::handle_pointer_button (platform::PointerButton button,
                                           bool down,
                                           points_t x,
                                           points_t y,
                                           points_t hud_width,
                                           points_t hud_height,
                                           PlayerCustomization& customization) {
    Action act;
    if (!m_open)
      return act;
    act.consumed = true;
    if (snow_scene ()) {
      if (down)
        m_snow_time.reset ();
      return act;
    }
    m_hover = std::pair { x, y };

    if (button != platform::PointerButton::Primary)
      return act;

    if (!down) {
      m_dragging = false;
      return act;
    }

    const PanelLayout l = compute_layout (
      hud_width, hud_height, m_tab, customization.avatar.tailored ());
    if (!l.panel.contains (x, y)) {
      m_dragging = true;
      return act;
    }

    if (l.tab_avatar.contains (x, y)) {
      if (m_tab != Tab::Avatar) {
        m_tab = Tab::Avatar;
        m_row = character_row;
        act.tab_changed = true;
      }
      return act;
    }
    if (l.tab_vehicle.contains (x, y)) {
      if (m_tab != Tab::Vehicle) {
        m_tab = Tab::Vehicle;
        m_row = 0;
        act.tab_changed = true;
      }
      return act;
    }
    if (l.btn_randomize.contains (x, y)) {
      return handle_key (platform::Key::R, true, customization);
    }
    if (l.btn_start.contains (x, y)) {
      act.finished = true;
      return act;
    }

    if (m_tab == Tab::Avatar) {
      for (int row : { character_row, size_row, 0, 7, 8, 9, 10, 11, 12 }) {
        if (row > 0 && customization.avatar.tailored ())
          return act;
        const bool left = stepper_left_rect (l, row).contains (x, y);
        if (left || stepper_right_rect (l, row).contains (x, y)) {
          m_row = row;
          step_row (left ? -1 : 1, customization, act);
          return act;
        }
      }
      const auto check_swatches =
        [&] (int row, std::size_t count, std::size_t& slot) -> bool {
        for (std::size_t i = 0; i < count; ++i) {
          if (swatch_rect (l, row, i, count).contains (x, y)) {
            m_row = row;
            slot = i;
            if (row == 3)
              customization.avatar.hairstyle = HairStyle::Cap;
            act.avatar_changed = true;
            return true;
          }
        }
        return false;
      };
      if (check_swatches (1,
                          customization_palettes::skins ().size (),
                          customization.avatar.skin) ||
          check_swatches (2,
                          customization_palettes::hairs ().size (),
                          customization.avatar.hair) ||
          check_swatches (3,
                          customization_palettes::caps ().size (),
                          customization.avatar.cap) ||
          check_swatches (4,
                          customization_palettes::jackets ().size (),
                          customization.avatar.jacket) ||
          check_swatches (5,
                          customization_palettes::trousers ().size (),
                          customization.avatar.trousers) ||
          check_swatches (6,
                          customization_palettes::packs ().size (),
                          customization.avatar.pack))
        return act;
    } else {
      if (stepper_left_rect (l, 0).contains (x, y)) {
        m_row = 0;
        step_row (-1, customization, act);
        return act;
      }
      if (stepper_right_rect (l, 0).contains (x, y)) {
        m_row = 0;
        step_row (1, customization, act);
        return act;
      }
      VehiclePaint& vp = customization.vehicle.active ();
      const std::size_t paint_count =
        customization_palettes::vehicle_paints ().size ();
      for (std::size_t i = 0; i < paint_count; ++i) {
        if (swatch_rect (l, 1, i, paint_count).contains (x, y)) {
          m_row = 1;
          vp.paint = i;
          vp.touch ();
          return act;
        }
      }
      for (std::size_t i = 0; i < paint_finish_count; ++i) {
        if (finish_pill_rect (l, 2, i).contains (x, y)) {
          m_row = 2;
          vp.finish = static_cast<PaintFinish> (i);
          vp.touch ();
          return act;
        }
      }
      for (std::size_t i = 0; i < rim_style_count; ++i) {
        if (swatch_rect (l, 3, i, rim_style_count).contains (x, y)) {
          m_row = 3;
          vp.rims = static_cast<RimStyle> (i);
          vp.touch ();
          return act;
        }
      }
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
    if (!m_dragging || !std::isfinite (points_value (dx)) ||
        !std::isfinite (points_value (dy)))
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
    if (customization.avatar.dressed ().hairstyle == HairStyle::Yule)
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
    const auto vehicle_focus = hiker_at + (normal_focus - hiker_at) * ride;
    position_t subject = position (
      position_value (avatar_focus) * inv_blend.numerical_value_in (one) +
      position_value (vehicle_focus) * blend.numerical_value_in (one));

    meters_t avatar_dist =
      2.87f * u::m - 1.89f * u::m * m_detail.numerical_value_in (one);
    // Keep the boots and the near bumper inside the uncovered part
    // of the view when the control panel takes up half a phone screen.
    const Rect panel = compute_layout (width, height, m_tab).panel;
    const points_t edge = panel.x + panel.w;
    const points_t h = std::max (1.f * u::pt, height);
    const auto fit =
      (h / std::max (1.f * u::pt, width - edge)).numerical_value_in (one);
    const meters_t veh_dist =
      vehicle_showcase_distance (customization.vehicle.starting_vehicle) *
      std::clamp (1.43f * fit, 1.14f, 1.55f);
    auto yaw = m_orbit_yaw;
    auto pitch = m_orbit_pitch;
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
    const meters_t screen_shift =
      (snow_scene () ? meters_t {} : dist) *
      std::clamp (libm::tan (23.f * PI / 180.f * u::rad) *
                    (edge / h).numerical_value_in (one),
                  .10f,
                  .37f);
    const position_t target = subject - quantity_cast<isq::position_vector> (
                                          along (cam_right, screen_shift));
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

    const bool tailored =
      m_tab == Tab::Avatar && customization.avatar.tailored ();
    const PanelLayout l = compute_layout (width, height, m_tab, tailored);
    const DisplayColor panel_bg (0.045f, 0.060f, 0.078f);
    const DisplayColor border_col (0.94f, 0.96f, 0.99f);
    const DisplayColor pill_bg (0.13f, 0.16f, 0.20f);
    const DisplayColor pill_hover (0.20f, 0.24f, 0.30f);
    const DisplayColor accent (0.93f, 0.70f, 0.26f);
    const DisplayColor accent_hover (0.98f, 0.78f, 0.36f);
    const DisplayColor ivory (0.96f, 0.96f, 0.94f);
    const DisplayColor muted (0.72f, 0.76f, 0.80f);
    const DisplayColor dark_ink (0.07f, 0.08f, 0.10f);

    const auto hovered = [&] (const Rect& r) {
      return m_hover && r.contains (m_hover->first, m_hover->second);
    };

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

    // Subtle soft left gradient behind the panel for legibility over snow.
    const points_t panel_w_scrim =
      std::min (width, l.panel.x + l.panel.w + 64.0f * u::pt);
    dl.begin (render::Prim::Quads);
    dl.color (0.01f, 0.02f, 0.03f, 0.32f);
    dl.vertex (0.0f, 0.0f);
    dl.color (0.01f, 0.02f, 0.03f, 0.0f);
    dl.vertex (points_value (panel_w_scrim), 0.0f);
    dl.vertex (points_value (panel_w_scrim), points_value (height));
    dl.color (0.01f, 0.02f, 0.03f, 0.32f);
    dl.vertex (0.0f, points_value (height));
    dl.end ();

    // Main translucent frosted glass card.
    fill_rect (dl, l.panel, panel_bg, 0.86f * opacity[one]);
    stroke_rect (dl, l.panel, 1.0f * u::pt, border_col, 0.16f * opacity[one]);

    // Header text.
    if (l.header) {
      const points_t header_y = l.panel.y + 22.0f * u::pt;
      hud.draw_shaded (text,
                       l.content_x,
                       header_y,
                       m_startup ? "NEW JOURNEY" : "WORKSHOP",
                       ui_style (9.5f * u::pt,
                                 accent,
                                 0.92f * opacity[one],
                                 0.14f * scale_factor[one]));
      hud.draw_shaded (text,
                       l.content_x,
                       header_y + 24.0f * u::pt,
                       "Avatar & Ride",
                       ui_style (21.0f * u::pt,
                                 ivory,
                                 0.98f * opacity[one],
                                 0.01f * scale_factor[one]));
    }

    // Segmented tabs.
    const auto draw_tab = [&] (const Rect& r, const char* label, bool active) {
      const DisplayColor bg =
        active ? ivory : (hovered (r) ? pill_hover : pill_bg);
      const opacity_t a = (active ? 0.95f : 0.82f) * opacity[one];
      fill_rect (dl, r, bg, a);
      if (!active)
        stroke_rect (dl, r, 1.0f * u::pt, border_col, 0.14f * opacity[one]);
      const render::TextStyle ts = ui_style (12.5f * u::pt,
                                             active ? dark_ink : ivory,
                                             0.96f * opacity[one],
                                             0.04f * scale_factor[one]);
      if (active)
        hud.font ()->draw (text,
                           points_value (r.x + 0.5f * r.w),
                           points_value (r.y + 0.5f * r.h + 4.5f * u::pt),
                           label,
                           ts,
                           render::TextAlign::Center);
      else
        hud.draw_shaded (text,
                         r.x + 0.5f * r.w,
                         r.y + 0.5f * r.h + 4.5f * u::pt,
                         label,
                         ts,
                         render::TextAlign::Center);
    };
    draw_tab (l.tab_avatar, "Avatar", m_tab == Tab::Avatar);
    draw_tab (l.tab_vehicle, "Vehicle", m_tab == Tab::Vehicle);

    const auto draw_row_label =
      [&] (int row, const char* label, const char* value) {
        const points_t y = l.rows_top + static_cast<float> (row) * l.row_step;
        const bool focused = (m_row == row);
        if (focused) {
          const Rect bar { l.panel.x + 4.0f * u::pt,
                           y + 1.0f * u::pt,
                           3.0f * u::pt,
                           l.row_step - 8.0f * u::pt };
          fill_rect (dl, bar, accent, 0.90f * opacity[one]);
        }
        hud.draw_shaded (text,
                         l.content_x,
                         y + (l.label_width > points_t {}
                                ? l.row_step * .5f + 3.0f * u::pt
                                : 10.0f * u::pt),
                         label,
                         ui_style (10.5f * u::pt,
                                   focused ? ivory : muted,
                                   (focused ? 0.96f : 0.78f) * opacity[one],
                                   0.06f * scale_factor[one]));
        if (l.label_width > points_t {} && !(focused && l.header))
          return;
        hud.draw_shaded (text,
                         l.content_x + l.content_w,
                         l.label_width > points_t {} ? l.panel.y + 22.0f * u::pt
                                                     : y + 10.0f * u::pt,
                         value,
                         ui_style (11.0f * u::pt,
                                   ivory,
                                   0.90f * opacity[one],
                                   0.02f * scale_factor[one]),
                         render::TextAlign::Right);
      };

    const auto draw_stepper = [&] (int row,
                                   const char* label,
                                   const std::string& value,
                                   const char* badge) {
      draw_row_label (row, label, badge);
      const Rect left = stepper_left_rect (l, row);
      const Rect right = stepper_right_rect (l, row);
      const Rect mid { left.x + left.w + 4.0f * u::pt,
                       left.y,
                       right.x - left.x - left.w - 8.0f * u::pt,
                       left.h };
      fill_rect (
        dl, left, hovered (left) ? pill_hover : pill_bg, 0.90f * opacity[one]);
      fill_rect (dl,
                 right,
                 hovered (right) ? pill_hover : pill_bg,
                 0.90f * opacity[one]);
      fill_rect (dl, mid, pill_bg, 0.55f * opacity[one]);
      stroke_rect (dl, left, 1.0f * u::pt, border_col, 0.14f * opacity[one]);
      stroke_rect (dl, right, 1.0f * u::pt, border_col, 0.14f * opacity[one]);
      const points_t cy = left.y + 0.5f * left.h + 4.5f * u::pt;
      hud.draw_shaded (text,
                       left.x + 0.5f * left.w,
                       cy,
                       "<",
                       ui_style (13.0f * u::pt, ivory, 0.95f * opacity[one]),
                       render::TextAlign::Center);
      hud.draw_shaded (text,
                       right.x + 0.5f * right.w,
                       cy,
                       ">",
                       ui_style (13.0f * u::pt, ivory, 0.95f * opacity[one]),
                       render::TextAlign::Center);
      hud.draw_shaded (text,
                       mid.x + 0.5f * mid.w,
                       cy,
                       value,
                       ui_style (13.0f * u::pt,
                                 ivory,
                                 0.98f * opacity[one],
                                 0.01f * scale_factor[one]),
                       render::TextAlign::Center);
    };

    const auto draw_swatches = [&] (int row,
                                    const char* label,
                                    std::span<const SwatchOption> opts,
                                    std::size_t active_idx,
                                    bool first_is_factory = false) {
      if (opts.empty ())
        return;
      const std::size_t safe_idx = active_idx % opts.size ();
      draw_row_label (row, label, opts[safe_idx].name);
      for (std::size_t i = 0; i < opts.size (); ++i) {
        const Rect sr = swatch_rect (l, row, i, opts.size ());
        const bool on = (i == safe_idx);
        const bool hov = hovered (sr);
        if (first_is_factory && i == 0) {
          // Split badge indicating factory signature paint.
          const Rect half_l { sr.x, sr.y, 0.5f * sr.w, sr.h };
          const Rect half_r { sr.x + 0.5f * sr.w, sr.y, 0.5f * sr.w, sr.h };
          fill_rect (dl,
                     half_l,
                     DisplayColor (0.20f, 0.44f, 0.78f),
                     0.96f * opacity[one]);
          fill_rect (dl,
                     half_r,
                     DisplayColor (0.82f, 0.84f, 0.86f),
                     0.96f * opacity[one]);
        } else {
          fill_rect (dl, sr, opts[i].colour, 0.98f * opacity[one]);
        }
        if (on) {
          const Rect ring { sr.x - 1.5f * u::pt,
                            sr.y - 1.5f * u::pt,
                            sr.w + 3.0f * u::pt,
                            sr.h + 3.0f * u::pt };
          stroke_rect (dl, ring, 2.0f * u::pt, ivory, 0.98f * opacity[one]);
        } else if (hov) {
          stroke_rect (dl, sr, 1.5f * u::pt, ivory, 0.75f * opacity[one]);
        } else {
          stroke_rect (dl, sr, 1.0f * u::pt, dark_ink, 0.55f * opacity[one]);
        }
      }
    };

    if (m_tab == Tab::Avatar) {
      const AvatarCustomization& a = customization.avatar;
      constexpr const char* names[] = {
        "Hiker", "Gardener", "Santa Claus", "Elf"
      };
      draw_stepper (
        character_row, "CHARACTER", names[static_cast<int> (a.kind)], "G");
      constexpr const char* sizes[] = {
        "Tiny  1/8", "Small  1/2", "Normal",
        "Big  2x",   "Giant  5x",  "Giant  10x"
      };
      draw_stepper (size_row, "SIZE", sizes[static_cast<int> (a.size)], "");
      if (tailored) {
        draw_stepper (0,
                      "VIEW",
                      m_look == Look::Portrait ? "Portrait"
                      : m_look == Look::Back   ? "Back"
                                               : "Full length",
                      "");
      } else {
        const auto index = a.preset % look_count;
        const auto label =
          index < outfit_count
            ? customization_palettes::outfit_label (static_cast<Outfit> (index))
            : seasonal_looks[index - outfit_count];
        draw_stepper (0, "OUTFIT PRESET", label, "12 styles");
        draw_swatches (1, "SKIN", customization_palettes::skins (), a.skin);
        draw_swatches (2, "HAIR", customization_palettes::hairs (), a.hair);
        draw_swatches (3, "CAP", customization_palettes::caps (), a.cap);
        draw_swatches (
          4, "SHIRT", customization_palettes::jackets (), a.jacket);
        draw_swatches (
          5, "SHORTS", customization_palettes::trousers (), a.trousers);
        draw_swatches (6, "BACKPACK", customization_palettes::packs (), a.pack);
        const auto choice = [&]<class E, std::size_t N> (
                              int row,
                              const char* label,
                              E value,
                              const std::array<const char*, N>& names) {
          static_assert (N == static_cast<std::size_t> (E::Count));
          draw_stepper (
            row, label, names[static_cast<std::size_t> (value) % N], "");
        };
        choice (7,
                "CLOAK",
                a.cloak,
                std::array { "None", "Pine", "Rust", "Saffron" });
        choice (8,
                "NECKERCHIEF",
                a.neckerchief,
                std::array { "Ember", "Spruce", "Honey", "None" });
        choice (9,
                "BUILD",
                a.physique,
                std::array { "Trail", "Lean", "Broad", "Stocky" });
        choice (10,
                "HAIR & HATS",
                a.hairstyle,
                std::array { "Trail cap",
                             "Swept back",
                             "Cropped",
                             "Top knot",
                             "Long",
                             "Yule hat" });
        choice (11,
                "FACIAL HAIR",
                a.facial_hair,
                std::array { "Full beard", "Moustache", "Shaven", "Goatee" });
        choice (12,
                "EYEWEAR",
                a.eyewear,
                std::array { "None", "Glasses", "Sunglasses" });
      }
    } else {
      const VehicleCustomization& v = customization.vehicle;
      const VehiclePaint& vp = v.active ();
      const auto starters = customization_palettes::starter_vehicles ();
      const auto available = std::ranges::count_if (
        starters, [&] (Machine m) { return unlock_badges (m) <= m_badges; });
      const std::string idx_badge = std::to_string (available) + " open";
      draw_stepper (0,
                    "STARTING RIDE",
                    customization_palettes::vehicle_label (v.starting_vehicle),
                    idx_badge.c_str ());
      draw_swatches (1,
                     "BODY PAINT",
                     customization_palettes::vehicle_paints (),
                     vp.paint,
                     true);

      // Paint Finish pills.
      draw_row_label (
        2, "PAINT FINISH", customization_palettes::finish_label (vp.finish));
      for (std::size_t i = 0; i < paint_finish_count; ++i) {
        const PaintFinish f = static_cast<PaintFinish> (i);
        const Rect pr = finish_pill_rect (l, 2, i);
        const bool on = (vp.finish == f);
        fill_rect (dl,
                   pr,
                   on ? ivory : (hovered (pr) ? pill_hover : pill_bg),
                   (on ? 0.94f : 0.84f) * opacity[one]);
        if (!on)
          stroke_rect (dl, pr, 1.0f * u::pt, border_col, 0.14f * opacity[one]);
        const render::TextStyle ts = ui_style (11.5f * u::pt,
                                               on ? dark_ink : ivory,
                                               0.96f * opacity[one],
                                               0.02f * scale_factor[one]);
        if (on)
          hud.font ()->draw (text,
                             points_value (pr.x + 0.5f * pr.w),
                             points_value (pr.y + 0.5f * pr.h + 4.0f * u::pt),
                             customization_palettes::finish_label (f),
                             ts,
                             render::TextAlign::Center);
        else
          hud.draw_shaded (text,
                           pr.x + 0.5f * pr.w,
                           pr.y + 0.5f * pr.h + 4.0f * u::pt,
                           customization_palettes::finish_label (f),
                           ts,
                           render::TextAlign::Center);
      }

      // Wheel Rim swatches.
      draw_row_label (
        3, "WHEEL RIMS", customization_palettes::rim_label (vp.rims));
      for (std::size_t i = 0; i < rim_style_count; ++i) {
        const RimStyle rim = static_cast<RimStyle> (i);
        const Rect sr = swatch_rect (l, 3, i, rim_style_count);
        const bool on = (vp.rims == rim);
        fill_rect (dl,
                   sr,
                   customization_palettes::rim_swatch (rim),
                   0.98f * opacity[one]);
        if (on) {
          const Rect ring { sr.x - 1.5f * u::pt,
                            sr.y - 1.5f * u::pt,
                            sr.w + 3.0f * u::pt,
                            sr.h + 3.0f * u::pt };
          stroke_rect (dl, ring, 2.0f * u::pt, ivory, 0.98f * opacity[one]);
        } else if (hovered (sr)) {
          stroke_rect (dl, sr, 1.5f * u::pt, ivory, 0.75f * opacity[one]);
        } else {
          stroke_rect (dl, sr, 1.0f * u::pt, dark_ink, 0.55f * opacity[one]);
        }
      }
    }

    // Footer buttons: Randomize + Start Adventure / Done.
    fill_rect (dl,
               l.btn_randomize,
               hovered (l.btn_randomize) ? pill_hover : pill_bg,
               0.92f * opacity[one]);
    stroke_rect (
      dl, l.btn_randomize, 1.0f * u::pt, border_col, 0.22f * opacity[one]);
    hud.draw_shaded (
      text,
      l.btn_randomize.x + 0.5f * l.btn_randomize.w,
      l.btn_randomize.y + 0.5f * l.btn_randomize.h + 4.5f * u::pt,
      tailored ? "Next view" : "Randomize",
      ui_style (
        12.0f * u::pt, ivory, 0.96f * opacity[one], 0.02f * scale_factor[one]),
      render::TextAlign::Center);

    fill_rect (dl,
               l.btn_start,
               hovered (l.btn_start) ? accent_hover : accent,
               0.98f * opacity[one]);
    hud.font ()->draw (
      text,
      points_value (l.btn_start.x + 0.5f * l.btn_start.w),
      points_value (l.btn_start.y + 0.5f * l.btn_start.h + 4.5f * u::pt),
      m_startup ? "Start Adventure" : "Done",
      ui_style (13.0f * u::pt,
                dark_ink,
                0.98f * opacity[one],
                0.02f * scale_factor[one]),
      render::TextAlign::Center);

    // Subtle bottom hint line across the open showcase area.
    const points_t hint_x = l.panel.x + l.panel.w + 24.0f * u::pt;
    const points_t hint_y = height - 18.0f * u::pt;
    if (width - hint_x > 260.0f * u::pt) {
      hud.draw_shaded (
        text,
        hint_x,
        hint_y,
        platform::touch_controls () ? "Drag to rotate"
        : tailored && customization.avatar.kind == AvatarKind::Santa
          ? "C snow scene   ·   R next view   ·   Enter done"
        : tailored
          ? "Drag to rotate   ·   R next view   ·   G next   ·   Enter done"
        : width - hint_x > 465.0f * u::pt
          ? "Drag to rotate   ·   Tab switch   ·   R randomize   ·  "
            " Enter start   ·   Y reopen anytime"
          : "Drag to rotate   ·   Tab switch   ·   R randomize",
        ui_style (10.5f * u::pt,
                  ivory,
                  0.72f * opacity[one],
                  0.02f * scale_factor[one]));
    }
  }
}
