// What the walker does by hand, as the HUD and the scripts ask after it
// (the doing is the session's step, surroundings.hh).

#include <moppe/game/game.hh>
#include <moppe/shared/figure.hh>

namespace moppe {
  namespace game {
    Surroundings MoppeGame::surroundings (const AnimalGround* animals) const {
      return {
        .world = &world (),
        .surface = &surface (),
        .water = generated_world ().water_view (),
        .trunks = &m_trunk_field,
        .mushrooms = &m_mushrooms,
        .places = &m_places.layout,
        .pier = m_places.shore && m_places.shore->jetty
                  ? &*m_places.shore->jetty
                  : nullptr,
        .riga = &m_places.riga,
        .grill = m_places.sauna ? std::optional (terrain::nearest_image (
                                    m_places.sauna->world (sauna_layout::grill),
                                    session ().walker ().position (),
                                    places_period ()))
                                : std::nullopt,
        .convivial = &m_places.convivial,
        .base = &m_places.base,
        .bus = &m_places.bus,
        .rail = &m_places.rail,
        .ferry = &m_places.lift.ferry (),
        .nests = m_places.nests,
        .egg_seed = m_places.egg_seed (),
        .animal_ground = animals,
        .day_pace = m_sky.day ().pace,
        .day_turning = m_sky.day ().turning,
        .daylight = m_sky.sky ().daylight,
        .companions = m_company.snapshots (),
        .companion_clock = m_company.hours >= clock_time (0.0)
                             ? std::optional (m_company.hours)
                             : std::nullopt,
      };
    }

    std::optional<position_t>
    MoppeGame::peer_position (const CompanionSnapshot& peer) const {
      if (auto location = m_company.locate (session (), peer))
        return location->position;
      return std::nullopt;
    }

    void MoppeGame::apply_phone_send (const PhoneSendEvent& sent) {
      if (sent.decoration && !m_places.city.empty ())
        logic ().m_city_style.toggle (*sent.decoration, logic ().m_coins);
      if (sent.accepted_pin) {
        m_terminal.clear_lock ();
        m_heads_up.map.set_waypoint (*sent.accepted_pin);
      }
      if (sent.seq)
        m_company.send_chat (sent.seq, sent.text);
    }

    PhoneContext MoppeGame::phone_context () const {
      PhoneContext ctx;
      if (!m_generated_world || !m_session)
        return ctx;
      const GameLogicState& st = logic ();
      const position_t subject = session ().subject_position ();
      const plan_position_t here = plan (subject);
      const meters_t elev_asl =
        static_cast<float> (position_value (subject)[1]) * u::m;
      const meters_t ground_y =
        terrain::surface_elevation_value (world_ground ().elevation (here)) *
        u::m;
      ctx.doing = st.m_doing;
      ctx.on_moon = st.m_on_moon;
      if (const auto& name = m_heads_up.map.waypoint_name ())
        ctx.destination = *name;
      ctx.speed = session ().subject_speed_kmh ();
      ctx.elevation_asl = elev_asl;
      ctx.altitude_agl = std::max (0.0f * u::m, elev_asl - ground_y);
      ctx.clock = m_sky.sky ().clock;
      ctx.rain =
        std::clamp (st.m_weather.rain.numerical_value_in (one), 0.0f, 1.0f) *
        proportion[one];
      ctx.cloudiness =
        st.m_cloudiness.numerical_value_in (one) * proportion[one];
      ctx.basket_mushrooms = st.m_basket.total ();
      ctx.basket_eggs = st.m_basket.eggs;
      ctx.fish_total = st.m_fishing.creel.kept ();
      const auto& wildfire = session ().firefighting ().wildfire;
      ctx.wildfire_count = static_cast<int> (wildfire.active_count ());
      ctx.wildfire_clusters = static_cast<int> (
        wildfire.active_cluster_count (m_places.layout.period));
      ctx.camping = st.m_camp.hung || hearth_laid (st.m_camp);
      ctx.multiplayer_online = m_company.link != nullptr;
      ctx.self_jacket = figure::jacket_colour (m_company.outfit);
      const plan_extent_t period = m_places.layout.period;
      const auto home =
        m_rider_home ? m_rider_home->feet : plan (m_home_base_position);
      ctx.dist_from_home = length (terrain::torus_offset (here, home, period));
      ctx.coins = st.m_coins;
      ctx.city_style = st.m_city_style;
      ctx.has_city = !m_places.city.empty ();
      if (m_phone.taxi () && !st.m_on_moon && st.m_doing == Doing::on_foot () &&
          !st.m_camp.resting && !st.m_sauna.busy () &&
          !session ().carry.carried_by) {
        const auto offer = [&] (const char* name,
                                plan_position_t at,
                                std::optional<direction_t> facing = {}) {
          if (length (terrain::torus_offset (here, at, period)) > 5.f * u::m)
            ctx.taxi_stops.push_back (
              { name, terrain::wrap (at, period), facing });
        };
        if (const auto city = m_places.city.arrival ())
          offer ("City centre", city->pavement, city->inward);
        if (const auto sports = m_places.city.sports_entrance ())
          offer ("Sports centre", sports->pavement, sports->inward);
        if (const auto hotel = m_places.city.hotel_entrance ())
          offer ("Hotel", hotel->pavement, hotel->inward);
        offer ("Home", home);
        if (m_places.riga.hola)
          offer ("Hola",
                 plan (m_places.riga.hola->arrival),
                 m_places.riga.hola->facing);
        if (m_places.riga.fukusima)
          offer ("Fukušima",
                 plan (m_places.riga.fukusima->arrival),
                 m_places.riga.fukusima->facing);
        if (m_places.riga.kalna)
          offer ("Kalna",
                 plan (m_places.riga.kalna->arrival),
                 m_places.riga.kalna->facing);
      }

      // Nearest named place across the road network.
      const terrain::RoadNetwork& roads = generated_world ().roads ();
      meters_t best_dist = 1e6f * u::m;
      for (std::size_t i = 0;
           i < roads.places.size () && i < m_place_names.size ();
           ++i) {
        if (roads.places[i].kind == terrain::RoadPlace::Kind::Trailhead)
          continue;
        const meters_t d =
          length (terrain::torus_offset (here, roads.places[i].at, period));
        if (d < best_dist) {
          best_dist = d;
          ctx.nearest_place = m_place_names[i];
          ctx.place_distance = d;
        }
      }

      // Connected multiplayer friends.
      for (const RemotePeer& peer : m_company.peers) {
        if (!peer.snapshot)
          continue;
        const CompanionSnapshot& theirs = *peer.snapshot;
        const auto peer_pos = peer_position (theirs);
        if (!peer_pos)
          continue;
        ctx.peers.push_back (PhonePeerInfo {
          .player = peer.player,
          .name = outfit_name (peer.outfit),
          .jacket = figure::jacket_colour (peer.outfit),
          .doing = theirs.mode,
          .distance =
            length (terrain::torus_offset (here, plan (*peer_pos), period)),
        });
      }
      return ctx;
    }

    HudWorld MoppeGame::hud_world () const {
      const auto ride_state = [&] {
        using State = Navigator::RideState;
        if (logic ().m_doing.way != Doing::Way::driving)
          return State::normal;
        if (m_point.waiting)
          return State::waiting;
        if (m_point.age < m_point.route_blocked_until)
          return State::blocked;
        if (m_point.search.pending () && m_point.path.empty ())
          return State::searching;
        if (m_point.road &&
            (m_point.steering.paddling || m_point.road->turn.manoeuvring ()))
          return State::turning;
        return State::normal;
      };
      return { .session = session (),
               .world = generated_world (),
               .ground = world_ground (),
               .around = surroundings (),
               .company = m_company,
               .mushrooms = m_mushrooms,
               .places = m_places.layout,
               .bus = m_places.bus,
               .place_names = m_sign_names,
               .home_base = m_home_base_position,
               .sky = m_sky.sky (),
               .rider_home = m_rider_home ? std::optional (m_rider_home->feet)
                                          : std::nullopt,
               .sauna = m_places.sauna ? &*m_places.sauna : nullptr,
               .scan = scan_visible () ? &m_scan.current () : nullptr,
               .point_scan = point_view () ? &m_scan : nullptr,
               .pad_pointer = pad_aiming (),
               .fire_truck = &logic ().m_equip.fire_truck,
               .harvester = &logic ().m_equip.harvester,
               .rally_car = &logic ().m_equip.rally_car,
               .customizer = &m_customizer,
               .customization = &logic ().m_customization,
               .air_mail_time =
                 m_air_mail ? std::optional (m_air_mail->time) : std::nullopt,
               .rescue_cutscene = &m_rescue_cutscene,
               .base = &m_places.base,
               .phone = &m_phone,
               .phone_context =
                 m_phone.visible () ? phone_context () : PhoneContext {},
               .terminal = &m_terminal,
               .terminal_context =
                 m_terminal.open () ? terminal_context () : TerminalContext {},
               .fire_notice_age = m_fire_notice_age,
               .ride = m_point.road ? &*m_point.road : nullptr,
               .lead = m_point.lead ? &*m_point.lead : nullptr,
               .ride_state = ride_state (),
               .pace = m_point.en_route (logic ().m_doing) && !m_point.stopping
                         ? std::optional { m_point.pace }
                         : std::nullopt };
    }

    TerminalContext MoppeGame::terminal_context () const {
      TerminalContext ctx;
      if (!m_generated_world || !m_session)
        return ctx;
      const GameLogicState& st = logic ();
      const plan_extent_t period = m_places.layout.period;
      const position_t origin = m_places.base.vehicle_garage.valid
                                  ? m_places.base.vehicle_garage.at
                                  : m_home_base_position;
      ctx.radar_origin = origin;
      ctx.player_position = session ().subject_position ();
      ctx.period = period;
      ctx.clock = m_sky.sky ().clock;
      for (std::size_t i = 0; i < ctx.outlook.size (); ++i) {
        const clock_time_t when =
          st.m_day_hours + static_cast<double> (i) * ctx.forecast_step;
        ctx.outlook[i] = m_sky.forecast (when);
      }
      if (m_terminal.open () && !m_phone.messages ().empty ()) {
        const auto& msg = m_phone.messages ().back ();
        ctx.last_radio = msg.sender + ": " + msg.text;
      }
      ctx.rain =
        std::clamp (st.m_weather.rain.numerical_value_in (one), 0.0f, 1.0f) *
        proportion[one];
      ctx.cloudiness =
        st.m_cloudiness.numerical_value_in (one) * proportion[one];
      ctx.garage_door_open = st.m_garage_door_open > 0.5f * proportion[one];
      ctx.fire_alarm = m_manual_fire_alarm || m_rescue_cutscene.active ();
      WildfireSystem::Survey survey;
      const auto& wildfire = session ().firefighting ().wildfire;
      const auto fires = wildfire.active_clusters (period, survey);
      ctx.active_wildfires = static_cast<int> (wildfire.active_count ());
      ctx.active_fire_clusters = static_cast<int> (fires.size ());
      ctx.animal_count =
        static_cast<int> (session ().animals ().animals ().size ());
      ctx.mushroom_count = static_cast<int> (m_mushrooms.mushroom_count ());
      ctx.world_seed = static_cast<std::uint32_t> (recipe ().seed ().value);
      ctx.in_vehicle = st.m_doing != Doing::on_foot ();

      const auto add_contact = [&] (std::string id,
                                    std::string name,
                                    std::string detail,
                                    RadarCategory cat,
                                    const position_t& raw_pos,
                                    DisplayColor col) {
        const position_t near =
          x_of (period) > 1.0f * u::m && z_of (period) > 1.0f * u::m
            ? terrain::nearest_image (raw_pos, origin, period)
            : raw_pos;
        const plan_displacement_t off = plan (near) - plan (origin);
        const meters_t dist = length (off);
        const degrees_t brg = ProgrammingTerminal::compass_bearing (off);
        ctx.contacts.push_back (RadarContact {
          .id = std::move (id),
          .name = std::move (name),
          .detail = std::move (detail),
          .category = cat,
          .world_position = near,
          .offset_from_radar = off,
          .distance = dist,
          .bearing = brg,
          .color = col,
          .signal_strength =
            std::clamp (1.0f - meters_value (dist) / 11000.0f, 0.25f, 1.0f) *
            proportion[one],
        });
      };

      // 1. Vehicles & aircraft across the world (+ buses & companions).
      for (int i = 0; i < machine_count; ++i) {
        const Machine m = static_cast<Machine> (i);
        const position_t pos = session ().machine_body (m).position;
        const plan_displacement_t off =
          x_of (period) > 1.0f * u::m && z_of (period) > 1.0f * u::m
            ? terrain::torus_offset (plan (origin), plan (pos), period)
            : plan (pos) - plan (origin);
        // Skip everyday vehicles parked right underneath inside the garage
        // bays.
        if (length (off) < 24.0f * u::m)
          continue;
        const MachineKind& mk = machine_kind (m);
        std::string label = mk.name;
        if (label.starts_with ("the ") || label.starts_with ("The "))
          label.erase (0, 4);
        if (!label.empty ())
          label[0] = static_cast<char> (
            std::toupper (static_cast<unsigned char> (label[0])));
        const bool flying_type = mk.medium == Medium::air;
        const bool water_type = mk.medium == Medium::water;
        const std::string detail =
          flying_type ? "Aircraft / spacecraft transponder"
                      : (water_type ? "Watercraft beacon" : "Ground vehicle");
        const DisplayColor col =
          flying_type  ? DisplayColor (0.36f, 0.84f, 1.00f)
          : water_type ? DisplayColor (0.28f, 0.78f, 0.96f)
                       : DisplayColor (0.48f, 0.90f, 1.00f);
        add_contact ("machine:" + std::to_string (i),
                     label,
                     detail,
                     RadarCategory::vehicles,
                     pos,
                     col);
      }
      const std::vector<BusPose> buses = m_places.bus.where (bus_time (st));
      for (std::size_t i = 0; i < buses.size (); ++i) {
        add_contact ("bus:" + std::to_string (i),
                     "Line Bus #" + std::to_string (i + 1),
                     "Scheduled loop bus in transit",
                     RadarCategory::vehicles,
                     buses[i].position,
                     DisplayColor (0.98f, 0.52f, 0.24f));
      }
      for (const RemotePeer& peer : m_company.peers) {
        if (!peer.snapshot)
          continue;
        const CompanionSnapshot& theirs = *peer.snapshot;
        const std::optional<position_t> p = peer_position (theirs);
        if (!p)
          continue;
        ++ctx.companions;
        std::string detail = travel_label (theirs.mode);
        const RadarTrack& track = m_terminal.track ();
        if (track.active && track.id.starts_with ("fire:")) {
          const plan_position_t fire = plan (track.target_position);
          const meters_t remaining =
            length (terrain::torus_offset (plan (*p), fire, period));
          detail += "  /  " +
                    std::to_string (std::lround (meters_value (remaining))) +
                    " m to fire";
        }
        add_contact ("peer:" + std::to_string (peer.player),
                     outfit_name (peer.outfit),
                     std::move (detail),
                     RadarCategory::vehicles,
                     *p,
                     figure::jacket_colour (peer.outfit));
      }

      // 2. Wildlife & livestock herds.
      const std::span<const Animal> all_animals =
        session ().animals ().animals ();
      const std::span<const Herd> herds = session ().animals ().herds ();
      std::vector<int> herd_counts (herds.size (), 0);
      std::vector<position_t> herd_pos (herds.size (), position (Vec3 ()));
      for (const Animal& a : all_animals) {
        if (a.indoors || a.herd >= herds.size ())
          continue;
        if (herd_counts[a.herd] == 0)
          herd_pos[a.herd] = a.position;
        ++herd_counts[a.herd];
      }
      for (std::size_t h = 0; h < herds.size (); ++h) {
        if (herd_counts[h] <= 0)
          continue;
        const Species sp = herds[h].species;
        const SpeciesTraits& tr = traits (sp);
        std::string label = herd_counts[h] > 1 ? tr.plural : tr.name;
        if (!label.empty ())
          label[0] = static_cast<char> (
            std::toupper (static_cast<unsigned char> (label[0])));
        label += " (" + std::to_string (herd_counts[h]) + ")";
        const DisplayColor col = tr.stock ? DisplayColor (0.64f, 0.92f, 0.40f)
                                          : DisplayColor (1.00f, 0.78f, 0.28f);
        add_contact ("herd:" + std::to_string (h),
                     label,
                     tr.stock ? "Farm grazing livestock"
                              : "Wild herd biosignature",
                     RadarCategory::wildlife,
                     herd_pos[h],
                     col);
      }

      // 3. Landmarks, engineered bases & named places.
      if (m_places.base.nasa_site.valid)
        add_contact ("base:nasa",
                     "NASA LC-39A",
                     "Orbital Space Shuttle launch complex",
                     RadarCategory::places,
                     m_places.base.nasa_site.at,
                     DisplayColor (0.36f, 0.72f, 1.00f));
      if (m_places.base.launch_site.valid)
        add_contact ("base:shuttle",
                     "Survey Launch Pad",
                     "Remote orbital survey launch site",
                     RadarCategory::places,
                     m_places.base.launch_site.at,
                     DisplayColor (0.98f, 0.64f, 0.24f));
      if (m_places.base.runway.valid) {
        const position_t mid =
          m_places.base.runway.start +
          quantity_cast<isq::position_vector> (along (
            m_places.base.runway.forward, 0.5f * m_places.base.runway.length));
        add_contact ("base:airfield",
                     "Bush Airfield",
                     "Graded runway & helipad",
                     RadarCategory::places,
                     mid,
                     DisplayColor (0.58f, 0.86f, 0.96f));
      }
      const terrain::RoadNetwork& roads = generated_world ().roads ();
      for (std::size_t p = 0;
           p < roads.places.size () && p < m_place_names.size ();
           ++p) {
        const terrain::RoadPlace& rp = roads.places[p];
        if (rp.kind == terrain::RoadPlace::Kind::Trailhead)
          continue;
        if (!place_kind (rp.kind).named)
          continue;
        std::string detail = "Named landmark";
        if (rp.kind == terrain::RoadPlace::Kind::Sanctuary)
          detail = "Highland sanctuary & signal beacon";
        else if (rp.kind == terrain::RoadPlace::Kind::Landing)
          detail = "Waterfront jetty & landing";
        else if (rp.kind == terrain::RoadPlace::Kind::LakeOutlet)
          detail = "River outlet & mill site";
        add_contact ("place:" + std::to_string (p),
                     m_place_names[p],
                     detail,
                     RadarCategory::places,
                     terrain::at_elevation (rp.at, rp.height),
                     DisplayColor (0.96f, 0.84f, 0.46f));
      }
      const terrain::RouteGraph& rg = generated_world ().route_graph ();
      for (std::size_t i = 0;
           i < rg.places.size () && i < m_route_place_names.size ();
           ++i) {
        const terrain::RoutePlace& rp = rg.places[i];
        const std::string& rname = m_route_place_names[i];
        if (rname.empty ())
          continue;
        using PK = terrain::PlaceKind;
        if (rp.kind != PK::Waterfall && rp.kind != PK::Summit &&
            rp.kind != PK::Village && rp.kind != PK::Harbor)
          continue;
        if (std::ranges::find (m_place_names, rname) != m_place_names.end ())
          continue;
        const char* desc = rp.kind == PK::Waterfall ? "Waterfall viewing deck"
                           : rp.kind == PK::Summit  ? "Mountain summit cairn"
                           : rp.kind == PK::Harbor  ? "Coastal harbor"
                                                    : "Nordic village";
        const meters_t elev =
          terrain::surface_elevation_value (world_ground ().elevation (rp.at)) *
          u::m;
        add_contact ("route:" + std::to_string (i),
                     rname,
                     desc,
                     RadarCategory::places,
                     at_height (rp.at, elev),
                     DisplayColor (0.94f, 0.78f, 0.48f));
      }

      // 4. Nature & Hazards: Active wildfires + rich edible mushroom patches.
      for (const WildfireCluster& fire : fires) {
        const plan_displacement_t offset =
          terrain::torus_offset (plan (origin), plan (fire.center), period);
        const degrees_t bearing = ProgrammingTerminal::compass_bearing (offset);
        add_contact (
          "fire:" + std::to_string (fire.anchor_seed),
          std::string (ProgrammingTerminal::cardinal_label (bearing)) +
            " forest fire",
          std::to_string (fire.burning_trees) +
            (fire.burning_trees == 1 ? " tree" : " trees") + "  /  peak " +
            std::to_string (std::lround (
              fire.peak_intensity.numerical_value_in (one) * 100)) +
            "%",
          RadarCategory::nature,
          fire.center,
          DisplayColor (1.00f, 0.36f, 0.16f));
      }
      // Cluster edible mushrooms within 750 m of the radar array into groves.
      const std::vector<std::uint32_t> near_m =
        m_mushrooms.within (origin, 750.0f * u::m);
      struct Grove {
        MushroomKind kind;
        position_t at;
        int count;
        std::uint32_t seed_id;
      };
      std::vector<Grove> groves;
      for (const std::uint32_t idx : near_m) {
        const MushroomSite& site = m_mushrooms.site (idx);
        if (!mushroom_edible (site.kind))
          continue;
        const position_t pos = m_mushrooms.base_near (idx, origin);
        bool merged = false;
        for (Grove& g : groves) {
          if (g.kind == site.kind &&
              length (plan (g.at) - plan (pos)) < 28.0f * u::m) {
            ++g.count;
            merged = true;
            break;
          }
        }
        if (!merged && groves.size () < 24)
          groves.push_back ({ site.kind, pos, 1, idx });
      }
      std::ranges::sort (groves, [] (const Grove& a, const Grove& b) {
        return a.count > b.count;
      });
      const std::size_t max_groves = std::min<std::size_t> (groves.size (), 8u);
      for (std::size_t i = 0; i < max_groves; ++i) {
        const Grove& g = groves[i];
        std::string label = mushroom_name (g.kind);
        if (!label.empty ())
          label[0] = static_cast<char> (
            std::toupper (static_cast<unsigned char> (label[0])));
        label += " patch (" + std::to_string (g.count) + ")";
        add_contact ("mushroom:" + std::to_string (g.seed_id),
                     label,
                     "Edible autumn foraging patch",
                     RadarCategory::nature,
                     g.at,
                     DisplayColor (0.34f, 0.96f, 0.66f));
      }

      return ctx;
    }

    void MoppeGame::open_terminal (ProgrammingTerminal::Tab tab) {
      if (!m_ready)
        return;
      close_phone ();
      dismiss_wheel ();
      m_heads_up.multiplayer_open = false;
      close_map_search ();
      m_heads_up.map.show (MapSheet::View::Closed);
      m_terminal.open_view (tab, terminal_context ());
      platform::set_text_input (tab == ProgrammingTerminal::Tab::shell);
      sync_pointer_capture ();
      m_live_input.clear ();
    }

    void MoppeGame::close_terminal () {
      if (!m_terminal.open ())
        return;
      m_terminal.close ();
      platform::set_text_input (false);
      sync_pointer_capture ();
    }

    void MoppeGame::apply_terminal_action (const TerminalAction& action) {
      if (action.closed) {
        platform::set_text_input (false);
        sync_pointer_capture ();
      }
      if (action.set_garage_door) {
        m_manual_garage_door = *action.set_garage_door;
        logic ().m_garage_door_open = *action.set_garage_door
                                        ? 1.0f * proportion[one]
                                        : 0.0f * proportion[one];
      }
      if (action.set_fire_alarm)
        m_manual_fire_alarm = *action.set_fire_alarm;
      if (action.recall_bike && m_session) {
        position_t spot = m_spawn_position;
        if (m_places.base.vehicle_garage.valid) {
          const VehicleGaragePlan& vg = m_places.base.vehicle_garage;
          spot = vg.at +
                 quantity_cast<isq::position_vector> (
                   along (vg.forward, vehicle_garage_half_depth + 4.5f * u::m));
          const meters_t gy = terrain::surface_elevation_value (
                                world_ground ().elevation (plan (spot))) *
                              u::m;
          spot = at_height (plan (spot), gy + 0.35f * u::m);
        }
        session ().bike ().reset (position_value (spot));
      }
      if (action.broadcast_message) {
        const PhoneContext ctx = phone_context ();
        if (ctx.peers.empty ())
          m_phone.receive_peer_message ("Mission Control",
                                        DisplayColor (0.24f, 0.90f, 1.00f),
                                        *action.broadcast_message,
                                        ctx.clock);
        else if (auto sent =
                   m_phone.send_message (*action.broadcast_message, ctx))
          apply_phone_send (*sent);
      }
      if (action.set_map_waypoint)
        m_heads_up.map.set_waypoint (*action.set_map_waypoint);
      if (action.clear_map_waypoint &&
          m_heads_up.map.waypoint () ==
            plan (m_terminal.track ().target_position))
        m_heads_up.map.clear_waypoint ();
      if (m_terminal.open ())
        platform::set_text_input (m_terminal.active_tab () ==
                                  ProgrammingTerminal::Tab::shell);
    }

    RadarVisualState MoppeGame::radar_visual_state () const {
      const RadarDishCommand cmd = m_terminal.dish_command ();
      return {
        .spin_multiplier = cmd.spin_multiplier,
        .locked_world_bearing = cmd.locked_world_bearing,
        .pulse_age = cmd.pulse_age,
      };
    }

    ScriptStage MoppeGame::script_stage () {
      return { .session = session (),
               .ground = world_ground (),
               .around = surroundings (),
               .places = m_places,
               .mushrooms = m_mushrooms,
               .spawn = m_spawn_position,
               .cameras = m_capture_camera,
               .renderer = m_renderer };
    }

  }
}
