#include <moppe/game/bird_shore.hh>
#include <moppe/game/eagle.hh>
#include <moppe/game/flocks.hh>
#include <moppe/game/forest.hh>
#include <moppe/game/oystercatcher.hh>
#include <moppe/game/sandpiper.hh>
#include <moppe/game/wagtail.hh>
#include <moppe/game/waterfowl.hh>
#include <moppe/game/world_places.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/runtime/decision.hh>
#include <moppe/shared/building_render.hh>
#include <moppe/spatial/geometry.hh>

#include <algorithm>
#include <cmath>
#include <random>

namespace moppe::game::sky {
  const Species& traits (Kind kind) {
    // In Kind order. Only settle() populates the world. The other rows
    // are starting points from docs/landscapes/birds.md for new encounters.
    static constexpr auto pace = u::m / u::s;
    static constexpr Species profiles[] {
      { .28f * u::m,
        11.f * u::Hz,
        7.f * u::m,
        9.f * pace,
        1.f * u::m,
        Voice::tsi_litt },
      { .24f * u::m,
        16.f * u::Hz,
        5.f * u::m,
        7.f * pace,
        4.f * u::m,
        Voice::teacher },
      { .34f * u::m,
        8.f * u::Hz,
        6.f * u::m,
        12.f * pace,
        3.f * u::m,
        Voice::twitter },
      { .39f * u::m,
        8.f * u::Hz,
        13.f * u::m,
        11.f * pace,
        16.f * u::m,
        Voice::whistle },
      { .91f * u::m,
        8.f * u::Hz,
        22.f * u::m,
        17.f * pace,
        12.f * u::m,
        Voice::quack },
      { .36f * u::m,
        10.f * u::Hz,
        16.f * u::m,
        10.f * pace,
        .18f * u::m,
        Voice::wee },
      { .82f * u::m,
        6.f * u::Hz,
        35.f * u::m,
        14.f * pace,
        3.f * u::m,
        Voice::pipe },
      { 2.22f * u::m,
        2.45f * u::Hz,
        120.f * u::m,
        17.f * pace,
        65.f * u::m,
        Voice::trumpet },
      { 2.1f * u::m, 2.5f * u::Hz, 140.f * u::m, 15.f * pace, 50.f * u::m }
    };
    return profiles[static_cast<unsigned> (kind)];
  }

  std::vector<Flock> settle (const WorldPlaces& places,
                             const WorldGround& land,
                             const ForestLandscape& forest,
                             position_t home,
                             unsigned seed) {
    MOPPE_PROFILE_ZONE ("startup.settle_birds");
    std::vector<Flock> out;
    std::mt19937 rng (seed ^ 0xb17d5u);
    const auto add = [&] (Site site,
                          std::vector<position_t> seats,
                          Kind kind = Kind::starling,
                          int group = 0) -> Flock& {
      const auto anchor = seats.front ();
      const auto n = static_cast<int> (seats.size ());
      out.push_back ({ .kind = kind,
                       .site = site,
                       .seed = unsigned (rng ()),
                       .seats = std::move (seats),
                       .count = group ? group : n,
                       .centre = anchor });
      return out.back ();
    };
    const auto& house = places.base.house;
    if (house.valid) {
      // Post tops of record_house_yard, in the cottage's own frame.
      const auto frame = building_frame (house.building);
      std::vector<position_t> posts;
      for (auto x : { .6f, 2.f, 3.4f, 4.8f })
        posts.push_back (position (frame.transform_point (Vec3 (
          x, meters_value (mesh_primitives::RailFence {}.height), 4.6f))));
      add (Site::fence, std::move (posts));
    }
    for (const auto& farm : places.layout.farms)
      if (farm.kept && !farm.ruined)
        for (const auto& b : farm.buildings)
          if (b.kind == Building::Kind::barn) {
            const auto frame = building_frame (b);
            std::vector<position_t> ridge;
            // tools/figure/farm.py: BARN_RIDGE + ridge board.
            for (int i = -4; i <= 4; ++i)
              ridge.push_back (
                position (frame.transform_point (Vec3 (i * 1.15f, 7.56f, 0))));
            add (Site::roof, std::move (ridge));
          }
    for (const auto& stop : places.bus.stops ())
      if (rng () % 3 == 0) {
        const auto base =
          stop.sign.point_for (terrain::world_origin, home, land.period ());
        add (Site::sign,
             { at_height (plan (base), y_of (base) + 2.55f * u::m) });
      }

    const auto ground = places.animal_ground (land);
    const auto fraction = [&] { return (rng () >> 8) * 0x1p-24f; };
    int trees = 0, fields = 0, flights = 0;
    for (int i = 0; i < 600; ++i) {
      const auto x = fraction ();
      const auto z = fraction ();
      const auto p =
        i < 150
          ? plan (home) + plan_displacement ((x - .5f) * 800.f * u::m,
                                             (z - .5f) * 800.f * u::m)
          : plan_position (x * x_of (ground.period), z * z_of (ground.period));
      const auto at = terrain::at_elevation (p, land.elevation (p));
      if (!ground.dry (p)) {
        if (flights < 24 && (i >= 150 || flights < 2)) {
          const auto water = terrain::at_elevation (p, land.still_water (p));
          add (Site::passage, { water }, Kind::crane, 13 + rng () % 16);
          if (flights % 6 == 0)
            add (Site::roost, { water });
          ++flights;
        }
        continue;
      }
      const auto cover = ground.pasture (p);
      if (trees < 12 && cover.forest > .25f * proportion[one]) {
        std::vector<position_t> crowns;
        for (const auto& t : forest.gather_trunks (at, 14.f * u::m)) {
          const auto species = static_cast<render::ForestSpecies> (t.species);
          if (species == render::ForestSpecies::Conifer ||
              species == render::ForestSpecies::Snag)
            crowns.push_back (
              t.point (t.height /
                       (species == render::ForestSpecies::Snag ? .95f : .9f)));
          if (crowns.size () == 5)
            break;
        }
        if (!crowns.empty ()) {
          add (Site::tree, std::move (crowns));
          ++trees;
        }
      } else if (fields < 45 && cover.forest < .13f * proportion[one] &&
                 (cover.grazed > .1f * proportion[one] ||
                  cover.fell + cover.bog < .1f * proportion[one])) {
        std::vector<position_t> seats;
        for (int j = 0; j < 12; ++j) {
          const auto east = (j % 4 + fraction () * .6f) * 1.4f * u::m;
          const auto q = p + plan_displacement (
                               east, (j / 4 + fraction () * .6f) * 1.6f * u::m);
          if (ground.dry (q) && !land.on_road (q, 1.f * u::m, true) &&
              ground.ground (q) == land.elevation (q))
            seats.push_back (terrain::at_elevation (q, land.elevation (q)));
        }
        if (seats.size () == 12) {
          add (Site::field, std::move (seats));
          ++fields;
        }
      }
    }
    const auto resident_rng = rng;
    // One bird per run, with three successive refuges. Leave the
    // starlings the other half of the gate.
    if (house.valid) {
      const auto frame = building_frame (house.building);
      const auto post = [&] (meters_t x) {
        return position (frame.transform_point (
          Vec3 (meters_value (x),
                meters_value (mesh_primitives::RailFence {}.height),
                4.6f)));
      };
      add (Site::fence,
           { post (-4.8f * u::m),
             post (-2.2f * u::m),
             position (frame.transform_point (
               displacement_value (LittleHousePlan::gate_stone))) },
           Kind::wagtail,
           1);
    }
    // Forage in the middle so either approach leaves somewhere to go.
    const auto feeding_run = [&] (Site site, std::vector<position_t> lane) {
      if (lane.size () != 3)
        return;
      add (site, std::move (lane), Kind::wagtail, 1);
      auto& bird = out.back ();
      bird.perch = bird.destination = 1;
      bird.centre = bird.seats[1];
      bird.safe = fraction () * 4.8f * u::s;
    };
    for (const auto& stop : places.bus.stops ()) {
      std::vector<position_t> lane;
      for (int i : { -1, 0, 1 }) {
        const auto p = plan (places.bus.point (stop.along + i * 10.f * u::m));
        if (ground.dry (p) && land.on_road (p, 1.f * u::m, false))
          lane.push_back (terrain::at_elevation (p, ground.ground (p)));
      }
      feeding_run (Site::field, std::move (lane));
    }
    for (const auto& bank : bird_shores (land, home, seed ^ 0xabaU)) {
      std::vector<position_t> strand;
      const auto side = spatial::left_of (bank.out);
      for (int i : { -1, 0, 1 }) {
        const auto p = plan (bank.feet) + plan (along (side, i * 6.f * u::m));
        const auto at = terrain::at_elevation (p, land.elevation (p));
        if (ground.dry (p) && y_of (at) > bank.level &&
            y_of (at) < bank.level + .45f * u::m &&
            ground.pasture (p).forest < .15f * proportion[one])
          strand.push_back (at);
      }
      feeding_run (Site::bank, std::move (strand));
    }
    const auto shores = bird_shores (land, home, seed);
    oystercatcher::settle (land, ground, shores, add);
    sandpiper::settle (out, land, shores, seed);
    rng = resident_rng;
    // Keep the earlier draws stable. Hunt out the back of the barn,
    // away from the door and the other buildings around the yard.
    const auto colony = [&] (const Building& b, bool roof) {
      const auto front = direction_value (b.forward);
      const auto frame = building_frame (b);
      const bool cottage = b.kind == Building::Kind::house;
      const meters_t wire = (cottage ? 2.42f : 3.25f) * u::m;
      const meters_t wall = (cottage ? -2.5f : -4.f) * u::m;
      std::vector<position_t> line;
      const int count = 2 + rng () % 4;
      for (int j = 0; j < count; ++j)
        line.push_back (position (
          frame.transform_point (roof ? Vec3 (-6.14f + .26f * j, 7.56f, 0)
                                      : Vec3 (-.65f + .26f * j,
                                              meters_value (wire),
                                              meters_value (wall) - .65f))));
      // One parent on the lip of the mud cup under the eave.
      if (!roof)
        line.push_back (position (frame.transform_point (Vec3 (
          .72f, meters_value (wire) + .44f, meters_value (wall) - .11f))));
      add (roof ? Site::roof : Site::wire, std::move (line), Kind::swallow);
      out.back ().outward = libm::atan2 (-front[0], -front[2]);
    };
    int barns = 0;
    for (const auto& farm : places.layout.farms)
      if (farm.kept && !farm.ruined)
        for (const auto& b : farm.buildings)
          if (b.kind == Building::Kind::barn)
            colony (b, barns++ % 3 == 2);
    if (!barns && house.valid)
      colony (house.building, false);
    const auto sites = out.size ();
    for (std::size_t j = 0; j < sites; ++j) {
      const auto& site = out[j];
      if (site.kind != Kind::starling ||
          (site.site != Site::field && site.site != Site::roost))
        continue;
      const auto at = site.centre;
      const bool water = site.site == Site::roost;
      if (water && land.frozen_water (plan (at)))
        continue;
      add (water ? Site::water : Site::field, { at }, Kind::swallow);
      out.back ().outward = fraction () * 2.f * PI * u::rad;
    }
    settle_mallards (out, places, land, home, seed);
    {
      MOPPE_PROFILE_ZONE ("startup.settle_eagles");
      eagle::settle (out, land, ground, forest, seed);
    }
    rng = resident_rng;
    // Work from the clearing inwards. gather_trunks gives whole tiles,
    // including the trees on the other side of a wrap seam.
    constexpr meters_t reach = 38.f * u::m;
    const auto tit_territory = [&] (position_t edge,
                                    const std::vector<mov::Trunk>& stand) {
      using Tree = render::ForestSpecies;
      constexpr meters_t feeding_height = 1.65f * u::m;
      std::vector<const mov::Trunk*> candidates;
      for (const auto& tree : stand) {
        const auto species = static_cast<Tree> (tree.species);
        if ((species == Tree::Broadleaf || species == Tree::Apple ||
             species == Tree::Oak || species == Tree::FellBirch) &&
            tree.height > feeding_height &&
            (tree.root - edge).magnitude () < reach)
          candidates.push_back (&tree);
      }
      std::ranges::stable_sort (candidates, {}, [edge] (const auto* tree) {
        return (tree->root - edge).magnitude ();
      });
      const auto first = out.size ();
      for (const auto* low : candidates) {
        const auto base = low->point (feeding_height);
        const auto at = base + as_move (displacement (tit_twig_reach, {}, {}));
        if (out.size () > first &&
            (at - out[first].centre).magnitude () > 16.f * u::m)
          continue;
        for (std::size_t j = 0; j < first; ++j)
          if (out[j].kind == Kind::tit &&
              length (terrain::torus_offset (
                plan (out[j].centre), plan (at), ground.period)) < 28.f * u::m)
            return;
        for (const auto& tree : stand) {
          const auto height = traits (Kind::tit).height;
          if (tree.height < height || (tree.root - edge).magnitude () <=
                                        (low->root - edge).magnitude ())
            continue;
          const auto to = tree.point (height) - base;
          if (y_of (to) < 1.3f * u::m || to.magnitude () < 4.f * u::m ||
              to.magnitude () > 8.f * u::m || length (plan (to)) < 3.f * u::m)
            continue;
          add (Site::tree,
               { at, at + as_move (displacement (.39f * u::m, {}, {})) },
               Kind::tit);
          out.back ().refuge = to;
          // Without a calendar, only snow on the ground brings pairs
          // together in neighbouring crowns. Each keeps its own alarm.
          if (out.size () - first == 4 ||
              land.snow_cover (plan (at)) < .42f * proportion[one])
            return;
          break;
        }
      }
    };
    std::vector<position_t> edges { home };
    for (const auto& farm : places.layout.farms)
      if (farm.kept && !farm.buildings.empty ())
        edges.push_back (farm.buildings.front ().at);
    for (const auto& stop : places.bus.stops ())
      edges.push_back (
        stop.sign.point_for (terrain::world_origin, home, land.period ()));
    for (const auto& flock : out)
      if (flock.site == Site::tree)
        edges.push_back (flock.centre);
    // Planting the trees round each edge is nearly all of the work, and
    // needs no order. The pairs choose among them in turn.
    std::vector<std::vector<mov::Trunk>> stands (edges.size ());
    {
      ForestLandscape::TrunkPlans plans;
      parallel_chunks (
        edges.size (), 1, [&] (std::size_t begin, std::size_t end) {
          for (auto i = begin; i < end; ++i)
            stands[i] =
              forest.gather_trunks (edges[i], reach + 8.f * u::m, &plans);
        });
    }
    for (std::size_t i = 0; i < edges.size (); ++i)
      tit_territory (edges[i], stands[i]);
    return out;
  }

  namespace {
    struct Facts {
      bool danger, outing;
      bool operator== (const Facts&) const = default;
    };
    enum class Action { settle, circle };
    using Turn = runtime::Decision<Facts, Action>;
    Turn::Rule guard () {
      for (;;) {
        const auto facts = std::get<Facts> (co_yield Turn::begin ());
        if (facts.danger)
          co_yield Turn::veto (
            [] (const Action& a) { return a == Action::settle; });
      }
    }
    Turn::Rule routine () {
      for (;;) {
        const auto facts = std::get<Facts> (co_yield Turn::begin ());
        co_yield Turn::offer (facts.outing ? Action::circle : Action::settle);
      }
    }
    Turn::Rule refuge () {
      for (;;) {
        co_yield Turn::begin ();
        co_yield Turn::offer (Action::circle);
      }
    }
    Turn::Game rules () {
      Turn::Game game;
      game.add (routine ());
      game.add (guard ());
      game.add (refuge ());
      return game;
    }
    constexpr auto climb = 3.f * u::s;
    constexpr auto quiet = 5.f * u::s;
  }

  void step (std::span<Flock> flocks,
             const AnimalGround& ground,
             std::span<const Presence> visitors,
             play_time_t now,
             clock_time_t day,
             seconds_t dt) {
    static thread_local runtime::CachedDecision<Facts, Action> decision (
      rules ());
    const auto hour = std::fmod (hours_since_midnight (day), 24.);
    const bool awake = hour >= 5 && hour < 21;
    for (auto& f : flocks) {
      const auto& bird = traits (f.kind);
      if (f.kind == Kind::wagtail) {
        wagtail::step (f, ground, visitors, awake, dt);
        continue;
      }
      if (f.kind == Kind::sandpiper) {
        sandpiper::step (f, ground.period, visitors, dt);
        continue;
      }
      if (f.site == Site::roost) {
        const auto dusk = std::min ((hour - 16.5) * 4, (18. - hour) * 4);
        f.count = int (320 * std::clamp (dusk, 0., 1.));
        continue;
      }
      if (f.site == Site::passage) {
        const auto start = f.seats.front ();
        const auto distance =
          bird.cruise * seconds_between (now, play_time (0));
        const auto p = terrain::wrap (
          plan (start) +
            plan_displacement (9.f * u::m *
                                 libm::sin (distance / (110.f * u::m) * u::rad),
                               distance),
          ground.period);
        auto floor = y_of (start);
        for (int k : { -1, 0, 1 })
          floor = std::max (
            floor,
            y_of (terrain::at_elevation (
              p, ground.ground (p + plan_displacement ({}, k * 30.f * u::m)))));
        f.centre = at_height (p, floor + bird.height);
        continue;
      }
      const auto cycle =
        std::fmod (seconds_into_play (now) + f.seed % 127, 127.);
      const bool swallow = f.kind == Kind::swallow;
      if (swallow && (f.site == Site::field || f.site == Site::water)) {
        f.count = awake ? 2 + int (f.seed % 5) : 0;
        f.lift = climb;
        continue;
      }
      const bool water = f.site == Site::afloat;
      const bool outing = f.kind == Kind::eagle
                            ? hour >= 10 && hour < 16
                            : !water && f.kind != Kind::mallard && awake &&
                                (swallow ? cycle < 86
                                 : f.kind == Kind::tit
                                   ? cycle > 118
                                   : cycle < (hour < 7 || hour > 18 ? 39 : 14));
      f.feeding = awake && (hour < 9 || hour > 17);
      f.sleeping = (!awake || (hour >= 11 && hour < 15)) && !water;
      auto nearest = meters_t::max ();
      bool pursued = false;
      for (const auto& v : visitors) {
        const auto reach = v.machine && f.kind == Kind::mallard
                             ? 30.f * u::m
                             : bird.wary * (v.machine ? 2.4f : 1.f);
        const auto d =
          terrain::nearest_image (f.centre, v.position, ground.period) -
          v.position;
        if (d.magnitude () >= reach + 30.f * u::m)
          continue;
        for (const auto& seat : f.seats) {
          const auto away =
            terrain::nearest_image (seat, v.position, ground.period) -
            v.position;
          const auto range = away.magnitude ();
          pursued |= range < reach * .69f;
          if (range < reach && range < nearest) {
            nearest = range;
            if (f.lift == seconds_t {} && f.kind != Kind::oystercatcher &&
                f.paddle == seconds_t {})
              f.escape = libm::atan2 (x_of (away), z_of (away));
          }
        }
      }
      const bool alarm = nearest < meters_t::max ();
      if (water && f.lift == seconds_t {}) {
        f.returning = false;
        f.paddle =
          std::clamp (f.paddle + (alarm ? dt : -dt), seconds_t {}, paddle_time);
        if (!pursued || f.paddle < .28f * u::s) {
          f.safe = {};
          continue;
        }
      }
      f.safe = alarm ? quiet : std::max (seconds_t {}, f.safe - dt);
      const bool fly =
        decision.choose ({ f.safe > seconds_t {}, outing }) == Action::circle;
      if (f.kind == Kind::oystercatcher) {
        oystercatcher::step (f, fly, dt);
        continue;
      }
      if (f.kind == Kind::eagle) {
        eagle::step (f, fly, now, dt);
        continue;
      }
      f.returning = !fly;
      f.lift =
        std::clamp (f.lift + (fly ? dt : -dt * .65f), seconds_t {}, climb);
      if (water && f.lift == climb)
        f.paddle = {};
    }
  }

  static Pose swallow_flight (const Flock& f,
                              int i,
                              seconds_t t,
                              radians_t phase,
                              const WorldGround* land) {
    const auto& bird = traits (Kind::swallow);
    const bool open = f.site == Site::field || f.site == Site::water;
    const auto seat = open ? f.centre : f.seats[i];
    const auto age = f.lift - i * .084f * u::s;
    if (age <= seconds_t {})
      return { seat, f.outward, .16f * u::rad, {}, {}, {} };

    // Stretch the beat along the field, climb at each narrow end.
    // Sample the same curve on either side of now so heading and pitch
    // also follow the dive off the wire and the flare on the way in.
    const auto radius = (13.f + 2.f * libm::sin (phase)) * u::m;
    const auto rate = bird.cruise / radius * u::rad;
    const auto turn = phase + t * rate;
    const auto cx = libm::cos (f.outward), sx = libm::sin (f.outward);
    const auto path = [&] (seconds_t dt) {
      const auto a = turn + dt * rate;
      const auto sweep = libm::sin (a);
      const auto s = std::clamp (
        seconds_value (age + (f.returning ? -.65f : 1.f) * dt), 0.f, 2.5f);
      const auto join = smoothstep (0.f, 2.5f, s);
      const auto x = radius * sweep * join;
      const auto z = ((open ? 0.f : 15.f) - 7.f * libm::cos (a) +
                      1.4f * libm::sin (a * 3.f + phase)) *
                       u::m * join +
                     8.f * u::m * s * (1.f - join);
      const auto p =
        plan (seat) + plan_displacement (cx * x + sx * z, cx * z - sx * x);
      const auto floor =
        land ? y_of (terrain::at_elevation (
                 p, std::max (land->elevation (p), land->still_water (p))))
             : y_of (seat) - (open ? 0.f : 3.25f) * u::m;
      const auto skim = (f.site == Site::water ? .28f : .68f) * u::m;
      const auto h = floor + skim +
                     bird.height * (sweep * sweep * sweep * sweep) +
                     .34f * u::m * (1.f + libm::sin (a * 5.f + phase));
      const auto dip = smoothstep (0.f, .43f, s);
      const auto start = y_of (seat) - dip * .71f * u::m;
      return at_height (p, std::max (floor + skim, start + (h - start) * join));
    };
    const auto travel = path (.025f * u::s) - path (-.025f * u::s);
    const auto yaw = libm::atan2 (x_of (travel), z_of (travel));
    const auto pitch = libm::atan2 (y_of (travel), length (plan (travel)));
    const auto sweep = libm::sin (turn);
    const auto bank = (.2f + .96f * sweep * sweep) * u::rad *
                      smoothstep (.3f, 2.f, seconds_value (age));
    // Two bursts on each long leg. Count from the turn rather than the
    // global beat so neighbours don't flap in unison. Glide at the apex.
    const auto leg = std::fmod (radians_value (turn) + .5f * PI, PI);
    const bool second = leg > .5f * PI;
    const auto elapsed = (leg - (second ? .5f : .2f) * PI) * u::rad / rate;
    const auto beats = 2 + (f.seed + i + 2 * int (second)) % 4;
    const auto cycle = scalar_value (elapsed * bird.beat);
    const auto spread =
      smoothstep (f.returning ? 0.f : .18f, .32f, seconds_value (age));
    const auto launch = scalar_value ((age - .18f * u::s) * bird.beat);
    const auto stroke =
      !f.returning && launch < 5.f    ? libm::sin (launch * 2.f * PI * u::rad)
      : cycle >= 0.f && cycle < beats ? libm::sin (cycle * 2.f * PI * u::rad)
                                      : 0.f;
    return { path ({}),
             yaw,
             pitch,
             bank,
             .77f * stroke * spread * u::rad,
             spread * proportion[one] };
  }

  namespace {
    Pose great_tit (const Flock& f, int i, play_time_t now, radians_t stroke) {
      const auto& bird = traits (f.kind);
      const auto age = f.lift - i * .086f * u::s;
      const auto travel = f.refuge.magnitude () / bird.cruise;
      if (age > seconds_t {} && age < travel) {
        const auto t = scalar_value (age / travel);
        const auto arc = libm::sin (t * PI * u::rad);
        const auto along_path =
          f.refuge * t +
          displacement ((i ? .42f : -.32f) * arc * u::m, .38f * arc * u::m, {});
        const auto heading = libm::atan2 (x_of (f.refuge), z_of (f.refuge));
        // Four strokes, tuck tight for two, flare to catch the twig.
        const auto flight = f.returning ? (travel - age) / .65f : age;
        const auto beat = std::fmod (scalar_value (flight * bird.beat), 6.f);
        const auto fold =
          smoothstep (3.6f, 4.3f, beat) * (1.f - smoothstep (5.5f, 6.f, beat));
        const auto flare = smoothstep (.79f, 1.f, f.returning ? 1.f - t : t);
        return { f.seats[i] + as_move (along_path),
                 heading + (f.returning ? PI : 0.f) * u::rad,
                 ((f.returning ? -.32f : .37f) + flare * .52f) * u::rad,
                 (i ? .32f : -.42f) * arc * u::rad,
                 stroke,
                 (1.f - fold * (1.f - flare)) * proportion[one] };
      }
      const auto seat =
        age >= travel ? f.seats[i] + as_move (f.refuge) : f.seats[i];
      const auto t =
        std::fmod (seconds_into_play (now) + f.seed % 7 + i * 3.4, 7.);
      // Plant both feet, roll under the twig, then spring upright and
      // take two short hops along it. The mate works the opposite way.
      const auto ramp = [t] (auto start, auto end) {
        return smoothstep (start, end, t);
      };
      const auto cling = ramp (2.1f, 2.38f) - ramp (2.93f, 3.18f);
      const auto hop = ramp (3.18f, 3.34f) - ramp (4.45f, 4.62f);
      const auto side = i ? -1.f : 1.f;
      const auto offset = displacement (
        side * hop * .105f * u::m, .19f * hop * (1.f - hop) * u::m, {});
      return { seat + as_move (offset),
               side * (.6f - hop * 1.25f) * u::rad,
               (.12f - .52f * hop) * u::rad,
               side * cling * 2.85f * u::rad,
               {},
               {} };
    }
  }

  Pose pose (const Flock& f, int i, play_time_t now, const WorldGround* land) {
    if (f.kind == Kind::eagle)
      return eagle::pose (f, i, now);
    if (f.kind == Kind::wagtail) {
      auto p = wagtail::pose (f);
      if (land && f.site != Site::fence && f.lift <= wagtail::run_up (f)) {
        const auto at = plan (p.feet);
        p.feet = terrain::at_elevation (at, land->elevation (at));
      }
      return p;
    }
    if (f.kind == Kind::sandpiper)
      return sandpiper::pose (f, now);
    const auto& bird = traits (f.kind);
    const auto t = seconds_between (now, play_time (0));
    const auto phase = (f.seed % 101 * .13f + i * 2.4f) * u::rad;
    if (f.kind == Kind::swallow)
      return swallow_flight (f, i, t, phase, land);
    const auto wave = libm::sin (phase + t * 1.2f * u::rad / u::s);
    const auto beat = phase + (2.f * PI * u::rad) *
                                scalar_value (t * bird.beat) *
                                (1.f + .025f * libm::sin (phase));
    const auto stroke =
      (.13f + (f.kind == Kind::mallard ? .52f : .81f) * libm::sin (beat)) *
      u::rad;
    if (f.kind == Kind::oystercatcher)
      return oystercatcher::pose (f, i, t, stroke);
    if (f.kind == Kind::tit)
      return great_tit (f, i, now, stroke);
    if (f.site == Site::roost) {
      // A travelling fold: neighbours turn together, with a delay down
      // the length of the stream. Keep the sky between the ribbons.
      const auto turn = t * .61f * u::rad / u::s - (i % 80) * .018f * u::rad;
      const auto bank = libm::sin (turn * 3.f);
      const auto r = (16.f + 2.f * libm::cos (phase) + (i / 80) * 1.1f) * u::m;
      const auto offset = displacement (
        r * libm::sin (turn),
        (59.f + 5.f * bank + 2.f * libm::sin (phase) + wave) * u::m,
        r * libm::cos (turn));
      return { f.centre + as_move (offset),
               turn + .5f * PI * u::rad,
               .3f * libm::cos (turn * 3.f) * u::rad,
               bank * u::rad,
               stroke,
               1.f * proportion[one] };
    }
    if (f.site == Site::passage) {
      const int rank = (i + 1) / 2;
      const auto side = i % 2 ? 1.f : -1.f;
      const auto offset =
        displacement ((side * rank * 2.5f + wave * .34f) * u::m,
                      (.28f * wave + .12f * rank) * u::m,
                      (-rank * 2.35f + .55f * libm::cos (phase)) * u::m);
      return { f.centre + as_move (offset),
               {},
               {},
               .07f * wave * u::rad,
               stroke * smoothstep (-1.f, -.6f, wave),
               1.f * proportion[one] };
    }
    const auto age = f.lift - (i % 7) * .062f * u::s;
    const bool water = f.site == Site::afloat;
    const auto start =
      water ? swim (f, i, t, age) : Pose { f.seats[i], phase, {}, {}, {}, {} };
    if (age <= seconds_t {})
      return start;
    // Expand into staggered lanes around a shared turn. The escape vector
    // washes out: peers need no packet for a bird or its wing phase.
    const auto rise = std::min (1.f, scalar_value (age / (climb - .4f * u::s)));
    const auto spread = smoothstep (0.f, .12f, rise);
    const auto radius = 17.f * u::m;
    const auto orbit = (f.seed % 43 * .15f - i * .105f) * u::rad +
                       scalar_value (bird.cruise * t / radius) * u::rad;
    // Clear the cottage eaves before turning across the roof, also on
    // approach. The nearest threat can be directly opposite the house.
    const bool yard = f.site == Site::fence;
    const auto turn = water  ? smoothstep (0.f, 1.f, rise)
                      : yard ? smoothstep (.24f, 1.f, rise)
                             : rise;
    const auto altitude = water && f.returning ? smoothstep (.09f, 1.f, rise)
                          : (yard || water)    ? rise * (2.f - rise)
                                               : rise;
    const auto r = (radius + (i % 3 - 1) * 1.7f * u::m) * turn;
    const auto dart =
      turn == 1.f
        ? meters_t {}
        : 7.f * u::m * libm::sin ((water ? rise : turn) * PI * u::rad);
    const auto offset =
      displacement (r * libm::sin (orbit) + dart * libm::sin (f.escape),
                    altitude * (bird.height + (wave + i % 4) * u::m),
                    r * libm::cos (orbit) + dart * libm::cos (f.escape));
    const auto radial = (f.returning ? -.65f : 1.f) * (1.f - rise);
    auto yaw =
      libm::atan2 (rise * libm::cos (orbit) + radial * x_of (offset) / radius,
                   -rise * libm::sin (orbit) + radial * z_of (offset) / radius);
    auto pitch = radial * .55f * u::rad;
    if (water) {
      // Face down the launch lane before banking into the orbit. Flare
      // in the opposite direction and turn back onto the swimming course.
      const auto lane = f.escape + (f.returning ? PI : 0.f) * u::rad;
      const auto approach =
        libm::atan2 (libm::sin (yaw - lane), libm::cos (yaw - lane));
      yaw = lane + approach * smoothstep (0.f, .36f, rise);
      const auto settle = f.returning ? spread : smoothstep (0.f, .045f, rise);
      yaw = start.yaw + libm::atan2 (libm::sin (yaw - start.yaw),
                                     libm::cos (yaw - start.yaw)) *
                          settle;
      pitch = start.pitch * (1.f - settle) +
              (f.returning ? .28f : .88f) * (1.f - rise) * settle * u::rad;
    }
    const auto seat =
      water ? start.feet + as_move ((f.seats[i] - start.feet) * turn)
            : start.feet;
    return { seat + as_move (offset), yaw,    pitch,
             -.44f * rise * u::rad,   stroke, spread * proportion[one] };
  }
}
