#include <moppe/game/riga_walk.hh>

#include <moppe/game/places.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace riga_walk {
    constexpr auto mm = .001f * u::m;

    // Model dimensions are in millimetres. Rotate the axes of a prop,
    // keeping its moving parent frame and local drawing in agreement.
    RigaFrame turned (const RigaFrame& frame, radians_t angle) {
      return { frame.at,
               unit_direction (
                 direction_value (frame.across ()) * libm::sin (angle) +
                 direction_value (frame.forward) * libm::cos (angle)) };
    }

    struct Builder {
      RigaWalkways& walk;
      const PlaceGround& land;

      void block (const RigaFrame& f,
                  displacement_t centre,
                  meters_t w,
                  meters_t h,
                  meters_t d,
                  bool deck = false) {
        const auto p = f.world (centre);
        walk.boxes.push_back ({
          .center = at_height (terrain::wrap (plan (p), land.period), y_of (p)),
          .x_axis = f.across (),
          .z_axis = f.forward,
          .half_extents = spatial_extent_in_metres (
            .5f * Vec3 (meters_value (w), meters_value (h), meters_value (d))),
          .walkable_floor = deck,
        });
      }

      void solid (const RigaFrame& frame,
                  int x,
                  int z,
                  int width,
                  int depth,
                  int high,
                  int base = 0) {
        block (frame,
               displacement (x * mm, (base + high / 2) * mm, z * mm),
               width * mm,
               high * mm,
               depth * mm);
      }

      void slab (const RigaFrame& frame,
                 int x,
                 int z,
                 int y,
                 int width,
                 int depth,
                 int thick = 100) {
        block (frame,
               displacement (x * mm, (y - thick / 2) * mm, z * mm),
               width * mm,
               thick * mm,
               depth * mm,
               true);
      }

      void bath (const RigaFrame& f) {
        slab (f, 4640, -3316, 173, 16240, 6632, 180);
        slab (f, 5740, 315, 202, 1410, 680);
        // Keep both the river door and the steam-room doorway open.
        solid (f, -880, 0, 8320, 193, 3200);
        solid (f, 9600, 0, 6320, 193, 3200);
        for (const int x : { -3480, 12760 })
          solid (f, x, -3316, 185, 6650, 3200);
        solid (f, 4640, -6632, 16240, 140, 3200);
        solid (f, 5070, -456, 95, 912, 2160, 170);
        solid (f, -880, 430, 8380, 455, 540);
        solid (f, 8900, 430, 4680, 455, 540);
        for (const int x : { 5916, 9106 })
          solid (f, x, -4660, 160, 3950, 2990);
        solid (f, 6760, -2686, 1740, 160, 2960);
        solid (f, 9330, -2686, 1100, 160, 2960);
        solid (f, 8764, -2135, 83, 1060, 2140, 170);
        solid (f, 11920, -2686, 1660, 160, 2960);
        solid (f, 9686, -644, 170, 1285, 3080);
        solid (f, 11800, -1285, 1920, 150, 3080);
        // Heater, L-shaped benches, first tread, washroom and WC.
        solid (f, 6800, -3020, 1120, 1630, 1690);
        solid (f, 6410, -4890, 660, 1630, 1370);
        solid (f, 7540, -6090, 2760, 830, 1370);
        solid (f, 7853, -5281, 2070, 790, 927);
        slab (f, 7910, -4667, 483, 1970, 420);
        solid (f, 11910, -534, 915, 642, 996);
        // Lounge table, bench, sofas and kitchen cupboards.
        solid (f, 2923, -3581, 1276, 1910, 870);
        solid (f, 1580, -3650, 890, 1660, 900);
        solid (f, 3000, -6020, 4650, 895, 982);
        solid (f, -2740, -5780, 1070, 832, 2200);
        solid (f, -1650, -4676, 3640, 635, 1285);
        solid (f, -2590, -1460, 1140, 2210, 1230);
      }

      void treehouse (const FukusimaSite& site) {
        const auto f = treehouse_frame (site);
        // These are actual treads and an elevated deck. A walker can
        // continue under the platform, with the stairs overhead.
        slab (f, 0, 0, 2329, 4610, 5920, 115);
        for (int i = 0; i < 12; ++i)
          slab (f, 2443 + 266 * i, 117, 2256 - 181 * i, 287, 1282, 137);
        for (int side : { -1, 1 }) {
          solid (f, 0, side * 2940, 4540, 90, 1000, 2310);
          solid (f, 2240, side * 1825 + 117, 95, 2250, 1000, 2310);
          for (int i : { 0, 3, 6, 9, 11 })
            solid (f,
                   2443 + 266 * i,
                   117 + side * 621,
                   80,
                   80,
                   1100,
                   2100 - 181 * i);
        }
        solid (f, -2239, 0, 94, 5850, 1000, 2310);
        for (int x : { -2168, 0, 2146 })
          for (int z : { -2776, -54, 2809 })
            solid (f, x, z, 207, 207, x >= 0 && z == -54 ? 2235 : 4920);
        solid (f, 2146, -801, 207, 207, 2580, 2329);
        // Mattress, low table, back cushion, and the upstairs decks.
        solid (f, -1630, 790, 890, 3690, 540, 2329);
        solid (f, -790, -2237, 2340, 823, 360, 2329);
        solid (f, -597, 670, 731, 759, 559, 2329);
        solid (f, 1250, -1710, 874, 1550, 1010, 2329);
      }

      void span (position_t a, position_t b, bool steps) {
        const auto run = length (plan (b) - plan (a));
        if (run < 100 * mm)
          return;
        const auto heading = direction_of (at_height (plan (b), y_of (a)) - a);
        const auto rise = y_of (b) - y_of (a);
        const auto flights = std::max (
          1, int (std::ceil (scalar_value (abs (rise) / (180 * mm)))));
        const auto count = std::max (flights,
                                     int (std::ceil (scalar_value (
                                       run / (steps ? 690 * mm : 1050 * mm)))));
        const auto length = run / count;
        const auto width = steps ? 2430 * mm : 1970 * mm;
        const auto planks =
          std::max (1, int (std::round (scalar_value (length / (166 * mm)))));
        // A single sloping deck passes through every tread centre.
        // Otherwise a sphere cast on a downhill edge can return its
        // vertical normal and miss the next tread underneath it.
        const auto axis = direction_of (b - a);
        const auto side = RigaFrame { a, heading }.across ();
        const auto up = unit_direction (
          normalized (cross (direction_value (axis), direction_value (side))));
        const auto centre = a + quantity_cast<isq::position_vector> (
                                  .5f * (b - a) - along (up, 65 * mm));
        walk.boxes.push_back ({
          .center = at_height (terrain::wrap (plan (centre), land.period),
                               y_of (centre)),
          .x_axis = side,
          .y_axis = up,
          .z_axis = axis,
          .half_extents = spatial_extent_in_metres (
            Vec3 (meters_value (width / 2),
                  .065f,
                  meters_value ((b - a).magnitude () / 2 + 20 * mm))),
          .walkable_floor = true,
        });
        for (int i = 0; i < count; ++i) {
          const auto mid =
            plan (a) + (plan (b) - plan (a)) * ((i + .5f) / count);
          const auto h = y_of (a) + rise * ((i + .5f) / count);
          const RigaFrame tread { at_height (mid, h), heading };
          walk.treads.push_back ({ tread, width, length, planks, steps });
          if (steps)
            for (int side : { -1, 1 })
              block (tread,
                     displacement (side * (width / 2 - 60 * mm), 417 * mm, {}),
                     74 * mm,
                     907 * mm,
                     length);
        }
      }

      void pier (const FukusimaSite& s) {
        span (s.steps.at, s.boardwalk.at, true);
        span (s.boardwalk.at,
              s.pier.world (displacement ({}, {}, -2110 * mm)),
              false);
        const auto& f = s.pier;
        slab (f, 0, 0, 0, 4500, 4460, 200);
        solid (f, 0, 1980, 4060, 616, 1050);
        solid (f, 0, 450, 1330, 681, 570);
        for (int side : { -1, 1 }) {
          solid (f, side * 1720, -1120, 760, 1820, 545);
          for (int z : { -2050, 2050 })
            solid (f, side * 2000, z, 145, 145, 2680);
        }
      }

      void riverbank (const FukusimaSite& s) {
        bath (s.sauna);
        if (s.waterfront)
          pier (s);
        treehouse (s);
        // The elbow and the last straight move with the path. Don't
        // continue the wall through the front of the sauna.
        solid (s.wall, 18750, 0, 12500, 256, 3130);
        solid (s.corner, 0, 4050, 235, 8100, 3100, -150);
        solid (s.corner, 2480, 8100, 5000, 235, 2930, -340);
        solid (turned (s.tail, .18f * u::rad), 12215, 0, 24430, 244, 2680);
        const auto bus = turned (s.bus, .008f * u::rad);
        slab (bus, 2440, 0, 136, 10500, 6012, 102);
        solid (bus, 1300, 0, 2490, 2480, 1600);
        solid (bus, -811, 0, 452, 1460, 1146);
        for (int side : { -1, 1 }) {
          solid (bus, 94, side * 1745, 910, 852, 2770);
          solid (s.hammock, side * 3610, -81, 393, 393, 4260);
        }
        solid (s.hammock, -725, 3090, 216, 216, 3414);
        solid (s.hammock, 605, -5140, 130, 130, 3445);
        solid (s.swing, -1490, -100, 378, 378, 4030);
        solid (s.swing, 0, 0, 795, 786, 972);
        solid (s.fire, 0, 0, 965, 965, 470);
        const auto bar = turned (s.bar, .178f * u::rad);
        solid (bar, -340, 2170, 5480, 815, 1260);
        solid (bar, 2870, 3050, 1080, 1640, 1260);
        solid (bar, -500, 340, 3660, 550, 1960);
        const auto container = turned (s.container, .027f * u::rad);
        solid (container, 0, 0, 6060, 2438, 2740);
        slab (container, 0, 1717, 120, 6759, 5878);
        slab (container, 0, 0, 2888, 6141, 2380);
        for (int i = 0; i < 13; ++i)
          slab (container, 3140 + 244 * i, 514, 2837 - 211 * i, 252, 1230);
        solid (container, -1702, -535, 1710, 778, 810, 2888);
        for (int z : { -1168, 1168 })
          solid (container, 0, z, 6030, 71, 795, 2875);
      }

      // Short panels follow the actual terrain. The gate is an opening
      // between the two runs, wide enough for a cargo bike.
      void fence (const RigaFrame& f, int x0, int z0, int x1, int z1) {
        const auto start = f.world (displacement (x0 * mm, {}, z0 * mm));
        const auto finish = f.world (displacement (x1 * mm, {}, z1 * mm));
        const auto run = finish - start;
        const auto count =
          int (std::ceil (scalar_value (run.magnitude () / (3500 * mm))));
        for (int i = 0; i < count; ++i) {
          const auto mid =
            plan (start) + (plan (finish) - plan (start)) * ((i + .5f) / count);
          const auto base = terrain::at_elevation (mid, land.ground (mid));
          block ({ base, direction_of (run) },
                 displacement ({}, 710 * mm, {}),
                 84 * mm,
                 1820 * mm,
                 run.magnitude () / count + 28 * mm);
        }
      }

      void fallen_maple (const RigaFrame& plot) {
        // The stump and the thicker, climbable part of the bole follow
        // the plan of k_branches. The finer twigs do not snag a walker.
        struct Section {
          int x, z, radius;
        };
        constexpr Section trunk[] {
          { 3750, -6677, 350 },   { 4217, -6482, 340 },  { 5365, -6771, 275 },
          { 7343, -8059, 224 },   { 9891, -10223, 178 }, { 10382, -12436, 136 },
          { 11376, -14008, 107 },
        };
        const auto place = [&] (Section p) {
          return plot.world (displacement (p.x * mm, {}, p.z * mm));
        };
        const auto fitted = [&] (plan_position_t p) {
          return terrain::at_elevation (p, land.ground (p));
        };
        const auto stump = fitted (plan (place (trunk[0])));
        solid ({ stump, plot.forward }, 0, 0, 625, 620, 820);
        for (std::size_t i = 1; i < std::size (trunk); ++i) {
          const auto a = place (trunk[i - 1]), b = place (trunk[i]);
          const auto d = b - a;
          const auto mid = plan (a) + (plan (b) - plan (a)) / 2;
          const auto diameter = (trunk[i - 1].radius + trunk[i].radius) * mm;
          block ({ fitted (mid), direction_of (d) },
                 displacement ({}, .43f * diameter, {}),
                 .84f * diameter,
                 diameter,
                 d.magnitude () + 64 * mm,
                 true);
        }
      }

      void garden (const KalnaSite& s) {
        fallen_maple (s.plot);
        const auto cottage = turned (s.house, -.048f * u::rad);
        solid (cottage, 0, 0, 7020, 11740, 5100, -1260);
        solid (cottage, -4120, 380, 2340, 5500, 4140, -1260);
        solid (turned (s.container, -.066f * u::rad), 0, 0, 2991, 2438, 2591);
        solid (s.workbench, 0, 0, 740, 2910, 815);
        solid (s.bench, 0, 0, 490, 1700, 784);
        solid (turned (s.beds, -.481f * u::rad), 0, 0, 1242, 843, 577);
        solid (turned (s.second_bed, .967f * u::rad), 0, 0, 1205, 810, 539);
        solid (s.hammock, -1200, -2696, 139, 139, 2120);
        solid (s.hammock, 1287, 2693, 139, 139, 2120);
        const auto picnic = turned (s.picnic, .159f * u::rad);
        slab (picnic, 0, 0, 85, 2910, 2180);
        solid (picnic, 0, 0, 910, 1770, 835);
        for (int side : { -1, 1 })
          solid (picnic, side * 782, 0, 440, 1650, 490);
        const auto play = turned (s.playhouse, -.067f * u::rad);
        slab (play, 0, 0, 1242, 1980, 1810);
        solid (play, -321, 0, 1260, 1680, 1530, 1242);
        solid (play, -246, 0, 1360, 1520, 474);
        solid (play, 910, 0, 60, 1700, 600, 1240);
        for (int i = 0; i < 5; ++i)
          slab (play, 604, 1465 - 125 * i, 220 + 213 * i, 640, 142, 52);
        const auto blocks = turned (s.platforms, -.067f * u::rad);
        slab (blocks, -2013, -1055, 1052, 2524, 1883, 1052);
        slab (blocks, -1128, -2621, 425, 3535, 1135, 425);
        slab (blocks, -3879, -1382, 1323, 1685, 2343, 1323);
        const auto tunnel = turned (s.tunnel, .049f * u::rad);
        for (int sign : { -1, 1 })
          solid (tunnel, 0, sign * 993, 3012, 77, 1320);
        solid (tunnel, -1506, 0, 82, 1986, 1820);
        const auto back = turned (s.rear_beds, -.114f * u::rad);
        solid (back, 0, 0, 2023, 521, 488);
        solid (back, 0, 2682, 1697, 587, 310);
        const auto& f = s.fences;
        fence (f, -9229, -34571, 19279, -36540);
        fence (f, 19279, -36540, 21816, -4616);
        fence (f, 21816, -4616, 25277, 18817);
        fence (f, 25277, 18817, 25997, 30033);
        fence (f, -8009, 34961, -8660, -3240);
        fence (f, -9000, -15280, -9229, -34571);
        fence (f, -20840, 36560, -8009, 34961);
        fence (f, -8009, 34961, -1360, 32824);
        fence (f, 1731, 32937, 25997, 30033);
        if (s.across_road) {
          const RigaFrame east { s.streetfront.world (
                                   displacement (4550 * mm, {}, {})),
                                 s.streetfront.forward };
          solid (turned (east, .122f * u::rad),
                 9025,
                 5725,
                 18050,
                 11450,
                 12000,
                 -800);
          const RigaFrame west { s.streetfront.world (
                                   displacement (-24480 * mm, {}, 3540 * mm)),
                                 s.streetfront.forward };
          solid (turned (west, .122f * u::rad),
                 14620,
                 6715,
                 29240,
                 13430,
                 13000,
                 -800);
        }
      }
    };
  }

  RigaFrame treehouse_frame (const FukusimaSite& site) {
    return riga_walk::turned (site.treehouse, 3.09559265f * u::rad);
  }

  void RigaWalkways::build (const RigaSites& sites, const PlaceGround& land) {
    boxes.clear ();
    treads.clear ();
    riga_walk::Builder builder { *this, land };
    if (sites.fukusima)
      builder.riverbank (*sites.fukusima);
    if (sites.kalna)
      builder.garden (*sites.kalna);
  }

  std::optional<meters_t> RigaWalkways::hit (const RigaSites& sites,
                                             plan_extent_t period,
                                             position_t eye,
                                             direction_t ray,
                                             meters_t range) const {
    const auto down = -direction_value (ray)[1];
    if (down <= .001f)
      return {};
    const auto distant = [&] (const RigaFrame& f) {
      return length (terrain::torus_offset (plan (f.at), plan (eye), period)) >
             range + 90.f * u::m;
    };
    if ((!sites.fukusima || distant (sites.fukusima->sauna)) &&
        (!sites.kalna || distant (sites.kalna->plot)))
      return {};
    std::optional<meters_t> result;
    for (const auto& box : boxes) {
      if (!box.walkable_floor)
        continue;
      const auto& half = extent_value (box.half_extents);
      const auto delta = eye - terrain::nearest_image (box.center, eye, period);
      const auto& up = direction_value (box.y_axis);
      const auto into = -dot (direction_value (ray), up);
      if (into <= .001f)
        continue;
      const auto d =
        (dot (displacement_value (delta), up) - half[1]) * u::m / into;
      if (d <= meters_t {} || d > range)
        continue;
      const auto p = displacement_value (delta + along (ray, d));
      if (std::abs (dot (p, direction_value (box.x_axis))) <= half[0] &&
          std::abs (dot (p, direction_value (box.z_axis))) <= half[2])
        result = range = d;
    }
    return result;
  }

  RigaPassage riga_passage (const RigaSites& sites,
                            plan_extent_t period,
                            position_t from,
                            position_t to) {
    using riga_walk::mm;
    const auto& s = sites.fukusima;
    if (!s)
      return {};
    const auto near = [&] (position_t p) {
      return terrain::nearest_image (p, from, period);
    };
    const auto tree = treehouse_frame (*s);
    // Each level shares all the preceding thresholds. The porch, the
    // bottom tread and the dry end of the pier are reached from land.
    enum Door { outside, stairs, bath, pier };
    struct Room {
      Door door = outside;
      std::vector<position_t> gates;
    };
    const auto room = [&] (position_t p) -> Room {
      const auto loft = tree.local (p, period);
      const auto x = x_of (loft), y = y_of (loft), z = z_of (loft);
      if (abs (x) <= 2320 * mm && abs (z) <= 2980 * mm && y > 1900 * mm)
        return { stairs,
                 { tree.world (displacement (6410 * mm, {}, 117 * mm)),
                   tree.world (
                     displacement (1360 * mm, 2329 * mm, 117 * mm)) } };
      if (x > 2300 * mm && x <= 5550 * mm && abs (z - 117 * mm) < 650 * mm &&
          y > 100 * mm)
        return { stairs,
                 { tree.world (displacement (6410 * mm, {}, 117 * mm)) } };

      const auto& f = s->sauna;
      const auto a = f.local (p, period);
      if (x_of (a) >= -3480 * mm && x_of (a) <= 12760 * mm &&
          z_of (a) >= -6632 * mm && z_of (a) <= 300 * mm) {
        Room r { bath,
                 { f.world (displacement (5740 * mm, {}, 1370 * mm)),
                   f.world (displacement (5740 * mm, 173 * mm, -1410 * mm)) } };
        if (x_of (a) > 5920 * mm && z_of (a) < -2300 * mm)
          r.gates.push_back (
            f.world (displacement (8180 * mm, 173 * mm, -1410 * mm)));
        if (x_of (a) > 5920 * mm && z_of (a) < -2700 * mm)
          r.gates.push_back (
            f.world (displacement (8180 * mm, 173 * mm, -3400 * mm)));
        return r;
      }

      if (!s->waterfront)
        return {};
      const auto& top = s->steps;
      const auto deck = top.local (p, period);
      const auto end = z_of (top.local (s->pier.at, period));
      const auto along = z_of (deck);
      const bool raft = abs (along - end) < 2250 * mm;
      if (along < -50 * mm || along > end + 2250 * mm ||
          abs (x_of (deck)) > (raft ? 2270 : 1215) * mm)
        return {};
      Room r { pier, { top.world (displacement ({}, {}, -1110 * mm)) } };
      if (along > 500 * mm)
        r.gates.push_back (top.at);
      if (raft)
        r.gates.push_back (s->pier.world (displacement ({}, {}, -1580 * mm)));
      return r;
    };

    const auto a = room (from), b = room (to);
    RigaPassage leg;
    const auto add = [&] (position_t point) {
      const auto p = near (point);
      const auto last = leg.path.empty () ? from : leg.path.back ();
      if (length (plan (p) - plan (last)) > 120 * mm)
        leg.path.push_back (p);
    };
    if (a.door != outside && a.door != b.door) {
      for (auto it = a.gates.rbegin (); it != a.gates.rend (); ++it)
        add (*it);
      leg.leaving = true;
    } else if (b.door != outside) {
      const auto entry = near (b.gates.front ());
      if (a.door == outside && length (plan (entry) - plan (from)) > 480 * mm)
        return { .approach = entry };
      // When leaving the upper room use the last landing before the
      // stair. A click further along the same deck needs no detour.
      for (auto i = a.gates.size (); i > b.gates.size (); --i)
        add (a.gates[i - 1]);
      for (auto i = a.gates.size (); i < b.gates.size (); ++i)
        add (b.gates[i]);
      add (to);
    }
    std::reverse (leg.path.begin (), leg.path.end ());
    return leg;
  }

  void add_riga_rooms (const RigaSites& sites,
                       std::vector<ChaseCamera::Room>& rooms) {
    using namespace riga_walk;
    if (const auto& site = sites.fukusima) {
      const auto& f = site->sauna;
      rooms.push_back ({
        .centre = f.world (displacement (4640 * mm, 173 * mm, -3316 * mm)),
        .x = f.across (),
        .half_x = 8090 * mm,
        .half_z = 3300 * mm,
        .ceiling = 2980 * mm,
        .cutaway = true,
      });
      const auto t = treehouse_frame (*site);
      rooms.push_back ({
        .centre = t.world (displacement ({}, 2329 * mm, {})),
        .x = t.across (),
        .half_x = 2300 * mm,
        .half_z = 2960 * mm,
        .ceiling = 2500 * mm,
        .cutaway = true,
      });
    }
  }
}
