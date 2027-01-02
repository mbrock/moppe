#include <moppe/game/camp.hh>
#include <moppe/game/game.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_company.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/sauna_ladder.hh>
#include <moppe/game/wagtail.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/shared/hola.hh>
#include <moppe/shared/irrigation_audio.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/shared/sand_play.hh>
#include <moppe/shared/yard_audio.hh>

namespace moppe::game {
  Soundscape MoppeGame::soundscape (const FrameView& frame) const {
    Soundscape scene;
    scene.arrival = m_point.finish && m_point.finish->crossed &&
                    m_point.age - *m_point.finish->crossed < .8f * u::s;
    // The camera turns the stereo image, but pulling back to see the
    // whole valley doesn't take the listener out from under the eaves.
    const auto feet = session ().subject_position ();
    const auto ear = at_height (plan (feet), y_of (feet) + 1.5f * u::m);
    const auto period = places_period ();
    // Only the close sounds of our own body recede as the camera
    // pulls away. Keep the environment centred on the walker.
    const auto camera = frame.camera.position;
    const auto ray = terrain::nearest_image (ear, camera, period) - camera;
    const meters_t distance = ray.magnitude ();
    const auto range = scalar_value (distance / (6.f * u::m));
    const auto gain =
      (1.f - smoothstep (.4f, 4.f, range)) / std::sqrt (1.f + range * range);
    const auto side =
      dot (ray.numerical_value_in (u::m), direction_value (frame.camera.right));
    scene.wearer = { gain * proportion[one],
                     side / std::max (2.f, meters_value (distance)) *
                       control_signal[one] };
    scene.body = logic ().m_body.pose ();
    scene.underwater = frame.visibility.underwater;

    const auto full = 1.f * proportion[one];
    if (logic ().m_doing == Doing::on_foot ()) {
      const auto& w = session ().walker ();
      scene.boots.phase = w.stride_phase ();
      if (w.grounded () && !w.skiing () && !w.skating () &&
          !logic ().m_sauna.climbing () && !logic ().m_camp.resting) {
        const auto speed = w.state ().stride_speed;
        if (speed > .1f * u::m / u::s) {
          const auto pace = speed.numerical_value_in (u::m / u::s);
          scene.boots.strength = full * smoothstep (0.f, 1.3f, pace) *
                                 (.52f + .48f * smoothstep (1.3f, 6.f, pace));
          const auto& ground = world_ground ();
          const auto at = plan (feet);
          const bool in_tunnel_foot = generated_world ()
                                        .road_surface ()
                                        .inside_tunnel (feet)
                                        .has_value ();
          const bool hard = logic ().m_sauna.under_roof ||
                            logic ().m_riga.in_hot_room || in_tunnel_foot ||
                            m_places.city.paved (at) ||
                            ground.on_road (at, .08f * u::m, true);
          scene.boots.hardness =
            (hard ? .93f : .32f) * (full - ground.snow_cover (at));
        }
      }
    } else if (logic ().m_doing == Doing::driving (Machine::bike)) {
      const auto& bike = session ().ridden_bike ();
      const auto pace = bike.velocity ().magnitude () / (30.f * u::m / u::s);
      scene.bike = {
        .pipe = { (.22f + .78f * gain) * proportion[one], scene.wearer.pan },
        .speed = std::clamp (scalar_value (pace), 0.f, 1.f) * full,
        .throttle =
          std::clamp (bike.thrust ().numerical_value_in (one), 0.f, 1.f) * full,
        .scrub = bike.grounded () ? bike.skid () : proportion_t {}
      };
    }

    const auto source = [&] (position_t at, meters_t reach) {
      const auto ray = terrain::nearest_image (at, ear, period) - ear;
      const meters_t distance = ray.magnitude ();
      const auto side = dot (ray.numerical_value_in (u::m),
                             direction_value (frame.camera.right));
      return Sound {
        (1.f - smoothstep (.03f, 1.f, scalar_value (distance / reach))) *
          proportion[one],
        side / std::max (3.f, meters_value (distance)) * control_signal[one]
      };
    };

    const auto& gallery = m_heads_up.gallery;
    if (gallery.active && gallery.near)
      for (int i = 0; i < 5; ++i)
        scene.bells[i] = { gallery.bells.since[i],
                           source (gallery.props[i], 72.f * u::m) };

    const auto now = bus_time (logic ());
    const auto land = world_ground ();
    for (const auto& flock : logic ().m_flocks) {
      if (!flock.count)
        continue;
      if (flock.kind == sky::Kind::eagle) {
        // A single high contact note between mates, no looping wing rush.
        const auto age = seconds_between (now, flock.departed);
        if (flock.count == 2 && flock.lift > seconds_t {} && age > 8.f * u::s &&
            age < 8.23f * u::s) {
          const auto sound =
            source (sky::pose (flock, 0, now).feet, 180.f * u::m);
          if (sound.gain > scene.whistle.gain)
            scene.whistle = sound;
        }
        continue;
      }
      const auto voice = sky::traits (flock.kind).voice;
      const auto reach = (voice == sky::Voice::trumpet ? 390.f
                          : voice == sky::Voice::pipe  ? 165.f
                                                       : 48.f) *
                         u::m;
      if ((terrain::nearest_image (flock.centre, ear, period) - ear)
            .magnitude () > reach + 32.f * u::m)
        continue;
      const auto leader = sky::pose (flock, 0, now, &land);
      auto wings = source (leader.feet, 18.f * u::m);
      wings.gain *= leader.spread.numerical_value_in (one) *
                    (.5f + .5f * libm::sin (leader.stroke));
      if (wings.gain > scene.wings.gain)
        scene.wings = wings;
      if (voice == sky::Voice::tsi_litt) {
        const auto age = flock.lift - sky::wagtail::run_up (flock);
        if (age > seconds_t {} && age < .25f * u::s) {
          const auto sound = source (leader.feet, 28.f * u::m);
          if (sound.gain > scene.wagtail.gain)
            scene.wagtail = sound;
        }
        continue;
      }
      if (voice == sky::Voice::pipe) {
        // The guard calls on the ground. The far end of the file
        // answers, then the two trade shorter notes over the water.
        if (flock.lift > seconds_t {} && flock.safe > seconds_t {}) {
          for (auto start : { 0.f, .39f, .93f, 1.22f, 1.48f }) {
            const auto age = flock.lift - start * u::s;
            if (age < seconds_t {} || age >= .20f * u::s)
              continue;
            const bool answer = start == .39f || start == 1.22f;
            const auto at =
              answer ? sky::pose (flock, flock.count - 1, now) : leader;
            const auto sound = source (at.feet, reach);
            if (sound.gain > scene.pipe.gain) {
              scene.pipe = sound;
              scene.pipe_age = age;
              scene.pipe_answer = answer;
            }
          }
        }
        continue;
      }
      if (voice == sky::Voice::twitter) {
        const bool flying = flock.lift > seconds_t {};
        const auto age = std::fmod (seconds_into_play (now) + flock.seed % 7,
                                    flying ? 3.7 : 7.);
        const bool launch =
          flying && !flock.returning && flock.lift < .12f * u::s;
        if (launch || age < (flying ? .11 : .83)) {
          auto sound = source (leader.feet, flying ? 17.f * u::m : 32.f * u::m);
          if (sound.gain > scene.twitter.gain) {
            scene.twitter = sound;
            scene.vit = flying;
          }
        }
        continue;
      }
      if (voice == sky::Voice::teacher) {
        const auto hour =
          std::fmod (hours_since_midnight (logic ().m_day_hours), 24.);
        const auto phrase =
          std::fmod (seconds_into_play (now) + flock.seed % 7, 7.);
        const auto sound = source (leader.feet, reach);
        if (flock.safe > seconds_t {} && flock.lift < .36f * u::s) {
          if (sound.gain > scene.scold.gain)
            scene.scold = sound;
        } else if (hour >= 5 && hour < 11 && flock.lift == seconds_t {} &&
                   phrase < 1.92) {
          const auto note = std::fmod (phrase, .48);
          auto& call = note < .13 ? scene.tea : scene.cher;
          if ((note < .13 || (note > .19 && note < .37)) &&
              sound.gain > call.gain)
            call = sound;
        }
        continue;
      }
      if (voice == sky::Voice::wee) {
        if (flock.lift > seconds_t {} && flock.lift < .65f * u::s) {
          const auto sound = source (leader.feet, reach);
          if (sound.gain > scene.sandpiper.gain)
            scene.sandpiper = sound;
        }
        continue;
      }
      const auto phrase =
        std::fmod (seconds_into_play (now) + flock.seed % 13, 13.);
      if (voice == sky::Voice::quack) {
        if (flock.sleeping && flock.lift == seconds_t {})
          continue;
        const auto elapsed =
          flock.safe > seconds_t {} ? seconds_value (flock.lift) : phrase;
        if (elapsed < 1.3) {
          const int note = int (elapsed / .26);
          const auto part = (elapsed - note * .26) / (.2 - .016 * note);
          auto sound = source (leader.feet, reach);
          sound.gain *= (1.f - .14f * note) * smoothstep (0.f, .12f, part) *
                        (1.f - smoothstep (.55f, 1.f, part));
          if (sound.gain > scene.quack.gain) {
            scene.quack = sound;
            scene.quack_pitch = (378.f - 21.f * note - 82.f * part) * u::Hz;
          }
        } else if (elapsed > 1.42 && elapsed < 1.68 && flock.count > 1) {
          const auto reply = source (sky::pose (flock, 1, now).feet, reach);
          if (reply.gain > scene.rasp.gain)
            scene.rasp = reply;
        }
        if (flock.site == sky::Site::afloat && flock.lift > seconds_t {} &&
            flock.lift < .34f * u::s) {
          const auto splash = source (flock.centre, reach);
          if (splash.gain > scene.spray.gain)
            scene.spray = splash;
        }
        continue;
      }
      if (phrase < .21 || (phrase > .37 && phrase < .54) ||
          (flock.safe > seconds_t {} && flock.lift < .22f * u::s)) {
        if (voice == sky::Voice::silent)
          continue;
        auto& call =
          voice == sky::Voice::trumpet ? scene.trumpet : scene.whistle;
        const auto sound = source (leader.feet, reach);
        if (sound.gain > call.gain)
          call = sound;
      }
    }

    if (const auto& k = m_places.riga.kalna) {
      auto& cue = scene.yard;
      const auto& play = logic ().m_riga.yard;
      const auto& tray = logic ().m_sand;
      irrigation::listen (scene, logic ().m_riga.water, k->water, source);
      for (auto door : { yard::store, yard::tunnel, yard::toilet }) {
        yard::listen (cue,
                      play.doors[door],
                      source (yard::threshold (*k, door).at, 12.f * u::m),
                      door == yard::store);
      }
      if (play.pushing) {
        const auto speed = session ().walker ().state ().stride_speed;
        const auto wheel = yard::wheel (yard::barrow (*k, play));
        cue.source = source (wheel.at, 10.f * u::m);
        cue.gravel =
          smoothstep (.07f, 1.65f, speed.numerical_value_in (u::m / u::s)) *
          full;
      } else if (play.sliding) {
        cue.source = source (feet, 12.f * u::m);
        const auto t = seconds_value (play.ride);
        cue.slide = full * smoothstep (.38f, 1.31f, t) *
                    (1.f - smoothstep (1.62f, 1.94f, t));
        cue.impact = full * (.37f * std::exp (-24.f * std::abs (t - .5f)) +
                             .67f * std::exp (-22.f * std::abs (t - 1.82f)));
      } else if (tray.active || !tray.falling.empty ()) {
        sand::listen (scene, tray, source (k->sand.at, 8.f * u::m));
        if (const auto& p = tray.country; p.active) {
          const auto& c = p.course;
          scene.arrival =
            c.celebration > seconds_t {} && c.celebration < .8f * u::s;
          if (c.hose)
            scene.watering.nozzle = cue.source;
          if (c.stroke > .2f * u::s && c.stroke < .6f * u::s)
            cue.grains = full;
          if (!p.driving) {
            scene.bike.pipe = cue.source;
            scene.bike.pipe.gain *= .34f;
            scene.bike.speed =
              scalar_value (abs (p.speed) / (.2f * u::m / u::s)) * full;
            const auto air = smoothstep (0.f, .09f, seconds_value (p.air));
            scene.bike.throttle =
              (p.go || p.back ? .75f - .45f * air : .08f) * full;
            if (p.preload > seconds_t {})
              scene.bike.throttle = full;
            scene.bike.pipe.gain *= 1.f - .65f * air;
            const auto hit = p.impact.numerical_value_in (one) *
                             std::exp (-16.f * seconds_value (p.landed));
            const bool wood = country::on_planks (p);
            cue.impact =
              std::max (cue.impact, (wood ? .98f : .54f) * hit * full);
            if (!wood)
              cue.grains = std::max (cue.grains, hit * full);
          }
        }
      }
    }

    if (const auto& site = m_places.sauna) {
      const auto& room = logic ().m_sauna;
      const auto& heat = room.heat;
      // Only a moving cover or shoulder strap brushes the wool.
      const auto fold =
        room.pack.moving () ? scalar_value (room.pack.age / SaunaPack::duration)
        : room.bed >= 0     ? room.bedding[room.bed].numerical_value_in (one)
                            : 0.f;
      const auto travel = 4.f * fold * (1.f - fold);
      const auto door = room.door.numerical_value_in (one);
      const auto shut = 1.f - room.entry.numerical_value_in (one);
      const auto baffle = room.area == SaunaArea::outside ? .83f * shut
                          : room.area == SaunaArea::lobby ? .67f * (1.f - door)
                          : room.area == SaunaArea::loft  ? .84f
                                                          : 0.f;
      scene.sauna = {
        .stove = source (site->world (sauna_layout::firebox), 12.f * u::m),
        .door =
          source (site->world (
                    room.outer_latch
                      ? sauna_layout::handle
                      : sauna_layout::inner_sill +
                          displacement (meters_t {}, 1.f * u::m, meters_t {})),
                  12.f * u::m),
        .block = source (site->world (sauna_layout::block), 18.f * u::m),
        .fire = heat.flame,
        .embers = heat.embers,
        .heat =
          smoothstep (20.f, 85.f, sauna_degrees (heat.air)) * proportion[one],
        .room = room.inside * (1.f - .58f * room.door.numerical_value_in (one)),
        .steam = heat.hiss,
        .water_age = room.splash,
        .door_age = room.latch,
        .split_age = room.split,
        .load_age = room.load,
        .step_age = room.climbing () ? sauna_ladder::contact_age (
                                         room.travelled,
                                         room.ladder == SaunaRoom::Traverse::up)
                                     : -1.f * u::s,
        .cloth = travel * travel * proportion[one],
        .partition = baffle * proportion[one],
        .opening = room.outer_latch ? heat.entry_open : heat.door_open,
      };
    }
    constexpr auto radius = 16.f * u::m;
    // Five close, low spruce skirts shelter as much as a dozen high crowns.
    constexpr auto skirt = .22f * proportion[one];
    constexpr auto crown = .08f * proportion[one];
    m_trunk_field.visit (ear, radius, [&] (const mov::Trunk& tree) {
      if (tree.tree_index == mov::Trunk::no_tree ||
          y_of (tree.root) + tree.height < y_of (ear))
        return;
      const auto distance = length (plan (tree.root) - plan (ear));
      const bool spruce =
        tree.species == std::uint8_t (render::ForestSpecies::Conifer);
      scene.canopy +=
        (spruce ? skirt : crown) *
        (1.f - smoothstep (.12f, 1.f, scalar_value (distance / radius)));
    });
    scene.canopy = std::min (scene.canopy, 1.f * proportion[one]);
    scene.birds =
      scene.canopy * frame.lighting.daylight.numerical_value_in (one);
    // The lens mask leaves trees to the continuous canopy estimate. A
    // single thin trunk shouldn't shut off the river like a barn wall.
    const auto shadow = [&] (displacement_t ray) {
      const auto hit = m_trunk_field.cast_mover (
        ear, {}, {}, .08f * u::m, ray, mov::MoverScene::Sweep::lens);
      return hit < 1.f * proportion[one] ? .97f * proportion[one]
                                         : scene.canopy * .85f;
    };
    scene.wind = 1.f * proportion[one];
    const auto wind = WildfireSystem::wind_direction (frame.environment.time);
    scene.wind_shadow = shadow (along (-wind, 22.f * u::m));
    if (generated_world ().road_surface ().inside_tunnel (ear).has_value ()) {
      scene.wind_shadow = std::max (scene.wind_shadow, .96f * proportion[one]);
      scene.birds = {};
    }

    // Listen along spokes, taking the loudest stretch of moving water.
    // A broad lake on its own shouldn't sound like rapids.
    if (const auto water = generated_world ().water_view ()) {
      constexpr auto reach = 48.f * u::m;
      position_t bank = ear;
      for (int i = 0; i < 12; ++i) {
        const auto angle = PI2 * u::rad * (i / 12.f);
        const auto way =
          unit_direction (Vec3 (libm::cos (angle), 0, libm::sin (angle)));
        for (auto r : { 3.f, 8.f, 15.f, 24.f, 36.f }) {
          const auto p =
            ear + quantity_cast<isq::position_vector> (along (way, r * u::m));
          const speed_t flow =
            water.sample<terrain::water_velocity> (p).magnitude ();
          if (flow < .15f * u::m / u::s)
            continue;
          const auto level = world_ground ().still_water (plan (p));
          if (level <= world_ground ().elevation (plan (p)))
            continue;
          const auto at = terrain::at_elevation (plan (p), level);
          auto sound = source (at, reach);
          sound.gain *=
            smoothstep (.1f, 1.7f, scalar_value (flow / (1.f * u::m / u::s)));
          if (sound.gain > scene.river.gain) {
            scene.river = sound;
            bank = at;
          }
        }
      }
      if (scene.river.gain > proportion_t {})
        scene.river_shadow = shadow (bank - ear);
    }

    const auto& ferry = m_places.lift.ferry ();
    // The first two seconds under way, in either direction. Looking back
    // on the timetable also works after a checkpoint or a wait at the dock.
    if (const auto boat = ferry.bus_at (0, now); boat && !boat->at_stop) {
      if (ferry.bus_at (0, now - 2.0 * u::s)->at_stop)
        scene.horn = source (boat->position, 940.f * u::m);
      // Hold a little of the hush after the horn, within sight of the bench.
      const bool aboard = logic ().m_doing == Doing::on_the_ferry ();
      if (ferry.ferry_wave (now, aboard) > proportion_t {})
        scene.farewell = .65f * source (boat->position, 160.f * u::m).gain;
    }

    for (std::size_t i = 0; i < m_places.bus.buses (); ++i) {
      const auto bus = *m_places.bus.bus_at (i, now);
      const auto diesel = source (bus.position, 130.f * u::m);
      if (diesel.gain <= scene.diesel.gain)
        continue;
      scene.diesel = diesel;
      scene.throttle = quantity_cast<proportion> (bus.speed / BusLine::cruise);
      scene.downshift =
        scene.throttle *
        smoothstep (.055f, .18f, std::abs (radians_value (bus.steer)));
    }

    // The engine catches when the driver is back in the seat. The
    // parked pickup stays quiet on the long wait under the eave.
    if (const auto& day = m_places.layout.market) {
      const auto time = market::phase (now);
      for (const auto& job : day->hauls) {
        const auto& home = job.homeward;
        const bool returning = home && time >= home->depart - 6.4f * u::s &&
                               time < home->arrive + 2.5f * u::s;
        if (!returning && (time < job.load.back || time >= job.unload.out))
          continue;
        const auto& run = day->traffic.runs[job.run];
        const auto truck = job.at (run, time);
        const auto q = truck.frame.at;
        if (length (terrain::torus_offset (plan (ear), q, period)) >
            92.f * u::m)
          continue;
        const auto motor =
          terrain::at_elevation (q, world_ground ().elevation (q));
        auto diesel = source (motor, 92.f * u::m);
        diesel.gain *= .69f;
        if (diesel.gain <= scene.diesel.gain)
          continue;
        scene.diesel = diesel;
        scene.throttle =
          std::min (1.f * proportion[one],
                    quantity_cast<proportion> (abs (truck.speed) /
                                               (14.2f * u::m / u::s)));
        scene.downshift =
          scene.throttle *
          smoothstep (.06f, .23f, std::abs (radians_value (truck.steer)));
      }
    }

    const auto fry = [&] (position_t place, seconds_t age, seconds_t turn) {
      auto pan = source (place, 12.f * u::m);
      const auto toss = seconds_value (age - turn);
      pan.gain *=
        (.72f + .28f * std::exp (-8.f * toss * toss)) *
        (1.f - smoothstep (.84f, 1.05f, scalar_value (age / Pan::frying)));
      if (pan.gain > scene.sizzle.gain)
        scene.sizzle = pan;
    };
    const auto& camp = logic ().m_camp;
    const auto hearth = [&] (position_t place, proportion_t burn) {
      auto fire = source (place, 14.f * u::m);
      fire.gain *= burn.numerical_value_in (one);
      if (fire.gain > scene.fire.gain)
        scene.fire = fire;
    };
    if (camp.fire)
      hearth (camp.hearth, fire_burn (camp, logic ().m_total_time));
    if (const auto meal =
          market::cooking_fire (m_places.layout.market.get (),
                                logic ().m_hospitality,
                                now,
                                period,
                                ear,
                                [&] (plan_position_t p) {
                                  return y_of (world_ground ().on_ground (p));
                                }))
      hearth (meal->at, meal->burn);
    if (const auto& f = m_places.riga.fukusima;
        f && length (terrain::torus_offset (
               plan (ear), plan (f->bus.at), period)) < 76.f * u::m) {
      const auto& play = logic ().m_riga;
      const auto clock = logic ().m_total_time;
      hearth (f->fire.world (riga::hearth), riga::pit_burn (play, clock));
      if (play.playing) {
        scene.decks = source (f->bus.world (riga::mixer), 54.f * u::m);
        scene.set_age = seconds_between (clock, play.downbeat);
      }
      const auto stove = source (f->sauna.world (riga::firebox), 12.f * u::m);
      if (stove.gain > scene.sauna.stove.gain) {
        const auto& heat = play.stove;
        const auto age = [clock] (play_time_t when) {
          return when < play_time (0.) ? -1.f * u::s
                                       : seconds_between (clock, when);
        };
        scene.sauna = {
          .stove = stove,
          .block = stove,
          .fire = heat.flame,
          .embers = heat.embers,
          .heat = smoothstep (20.f, 85.f, sauna_degrees (heat.air)) * full,
          .room = play.in_hot_room ? full : proportion_t {},
          .steam = heat.hiss,
          .water_age = age (play.poured),
          .split_age = age (play.split),
          .load_age = age (play.loaded),
        };
      }
    }
    if (const auto& ranch = m_places.riga.hola) {
      const auto& baths = logic ().m_riga.baths;
      for (unsigned i = 0; i < baths.size (); ++i) {
        const auto& bath = baths[i];
        if (bath.poured < play_time (0.))
          continue;
        const auto room = ranch->room (i);
        const auto stove = source (room.world (hola::stones), 9.f * u::m);
        if (stove.gain > scene.sauna.stove.gain)
          scene.sauna = { .stove = stove,
                          .fire = bath.heater.flame,
                          .embers = bath.heater.embers,
                          .steam = bath.heater.hiss,
                          .water_age = seconds_between (logic ().m_total_time,
                                                        bath.poured) };
      }
    }
    if (camp.steam_contact) {
      const auto age = steam_age (camp, logic ().m_total_time);
      if (age >= -pour_flight && age < 4.f * u::s) {
        scene.stones = source (camp.hot_stones, 12.f * u::m);
        scene.steam_age = age;
      }
    }
    if (const auto& pan = logic ().m_camp.pan; pan.on)
      fry (pan.place,
           seconds_between (logic ().m_total_time, pan.since),
           pan.turn_at);
    for (const auto& peer : m_company.snapshots ()) {
      if (peer.hearth_laid && peer.fire_burn > proportion_t {})
        hearth (peer.hearth, peer.fire_burn);
      if (peer.pan_on && peer.pan_cooked < 1.f * proportion[one])
        fry (peer.pan_place,
             Pan::frying * peer.pan_cooked.numerical_value_in (one),
             Pan::auto_turn);
    }
    return scene;
  }
}
