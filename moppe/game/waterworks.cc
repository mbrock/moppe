#include <moppe/game/waterworks.hh>

#include <moppe/game/model_mesh.hh>
#include <moppe/game/riga_sites.hh>
#include <moppe/game/yard.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/render/tube.hh>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace moppe::game {
  namespace plumbing {
    using render::DrawList;
    using render::Prim;
    using render::SurfaceDetail;
    using render::Texture;
    constexpr auto mm = .001f * u::m;
    const auto up = unit_direction (Vec3 (0, 1, 0));

    // The small fittings are dimensioned in millimetres. Rotate each
    // assembly about its own footing, retaining precision at map edges.
    position_t point (int x, int y, int z) {
      return at_height (plan_position (x * mm, z * mm), y * mm);
    }

    position_t offset (const RigaFrame& f, int x, int y, int z) {
      return f.world (displacement (x * mm, y * mm, z * mm));
    }

    RigaFrame mount (const RigaFrame& f, int x, int y, int z) {
      return { offset (f, x, y, z), f.forward };
    }

    position_t relative (position_t p, position_t origin) {
      return position (position_value (p) - position_value (origin));
    }

    // Spout and lever centres are authoritative in both hosts. The copper
    // run terminates closer to the crate than either hose socket.
    constexpr int reach[] { 214, 193, 474 };
    constexpr int height[] { 735, 711, 1363 };
    constexpr int stem[] { 106, 91, 122 };

    WaterTap tap (RigaFrame base, unsigned number) {
      return { base,
               offset (base, 0, height[number], reach[number]),
               offset (base, 0, height[number] + 108, stem[number]) };
    }

    void enter (DrawList& dl, const RigaFrame& f, position_t origin) {
      dl.push ();
      dl.mult (model_mesh::body_frame (relative (f.at, origin), f.forward, up));
    }

    void rod (DrawList& dl,
              position_t a,
              position_t b,
              meters_t radius,
              DisplayColor paint,
              int sides = 10) {
      dl.color (paint);
      dl.begin (Prim::Triangles);
      render::tube (dl, a, b, radius, sides);
      dl.end ();
    }

    void box (DrawList& dl,
              int x,
              int y,
              int z,
              int w,
              int h,
              int d,
              DisplayColor paint) {
      dl.push ();
      dl.translate (point (x, y, z));
      dl.scale (displacement_value (displacement (w * mm, h * mm, d * mm)));
      dl.color (paint);
      dl.cube (1.f * u::m);
      dl.pop ();
    }

    // Local timber texture coordinates keep the grain along a board.
    void timber (DrawList& dl,
                 const Texture* materials,
                 int x,
                 int y,
                 int z,
                 int width,
                 int high,
                 int depth,
                 DisplayColor paint) {
      dl.material (.008f, .84f, .022f);
      if (!materials) {
        box (dl, x, y, z, width, high, depth, paint);
        return;
      }
      dl.set_texture (materials);
      dl.surface_detail (SurfaceDetail::Wood);
      const std::array centre { x * mm, y * mm, z * mm };
      const std::array half { width * mm / 2, high * mm / 2, depth * mm / 2 };
      const std::array axes { unit_direction (Vec3 (1, 0, 0)),
                              up,
                              unit_direction (Vec3 (0, 0, 1)) };
      dl.begin (Prim::Quads);
      for (int face = 0; face != 3; ++face)
        for (int sign : { -1, 1 }) {
          const auto a = (face + 1) % 3, b = (face + 2) % 3;
          dl.normal (sign > 0 ? axes[face] : -axes[face]);
          dl.color (scale_display (
            paint, (face == 1 && sign < 0 ? .72f : 1.f) * scale_factor[one]));
          for (int i = 0; i < 4; ++i) {
            auto v = centre;
            v[face] += sign * half[face];
            v[a] += (i == 1 || i == 2 ? 1.f : -1.f) * half[a];
            v[b] += sign * (i >= 2 ? 1.f : -1.f) * half[b];
            dl.uv (meters_value (v[half[a] > half[b] ? b : a]) * 1.43f,
                   meters_value (v[half[a] > half[b] ? a : b]) * .85f);
            dl.vertex (displacement (v[0], v[1], v[2]));
          }
        }
      dl.end ();
      dl.set_texture (nullptr);
      dl.plain ();
    }

    constexpr DisplayColor iron (.196f, .211f, .211f);
    constexpr DisplayColor zinc (.69f, .70f, .68f);
    constexpr DisplayColor pewter (.42f, .46f, .46f);
    constexpr DisplayColor brass (.72f, .484f, .195f);
    constexpr DisplayColor copper (.747f, .419f, .248f);
    constexpr DisplayColor dark (.071f, .086f, .095f);
    constexpr DisplayColor pipe (.099f, .119f, .13f);
    constexpr DisplayColor blue (.109f, .39f, .66f);
    constexpr DisplayColor pine (.87f, .731f, .545f);
    constexpr DisplayColor timber_end (.60f, .416f, .269f);

    // Upright plastic compression joint. Flat shoulders take a spanner.
    void socket (DrawList& dl, int x, int y, int z) {
      dl.material (.037f, .52f, .22f);
      auto ring = [&] (int a, int b, int r, DisplayColor c, int sides = 12) {
        rod (dl, point (x, y + a, z), point (x, y + b, z), r * mm, c, sides);
      };
      ring (-62, 62, 20, pipe);
      for (int side : { -1, 1 }) {
        ring (side * 15, side * 52, 27, blue, 8);
        ring (side * 51, side * 58, 24, iron);
        ring (side * 13, side * 19, 28, dark);
        ring (side * 40, side * 44, 27, blue);
      }
    }

    void faucet (DrawList& dl, unsigned i) {
      const auto y = height[i] + 58, z = reach[i], pivot = stem[i];
      const bool sink = i == 2;
      dl.material (.75f, .36f, .18f);
      auto lengthwise =
        [&] (
          int start, int end, int radius, DisplayColor paint, int sides = 14) {
          rod (dl,
               point (0, y, start),
               point (0, y, end),
               radius * mm,
               paint,
               sides);
        };
      lengthwise (-103, z - 18, 12, copper);
      const int front = sink ? 58 : 40;
      lengthwise (front - 3, front + 4, 32, iron);
      lengthwise (front + 4, front + 10, 27, zinc);
      lengthwise (pivot - 39, pivot + 39, 19, sink ? pewter : brass);
      lengthwise (pivot - 32, pivot - 17, 25, brass, 6);
      lengthwise (pivot + 20, pivot + 38, 23, zinc, 6);
      rod (dl, point (0, y, z - 24), point (0, y - 18, z), 14 * mm, copper, 14);
      lengthwise (z - 26, z - 12, 15, copper);
      rod (dl, point (0, y - 13, z), point (0, y - 56, z), 13 * mm, copper, 14);
      rod (dl, point (0, y - 18, z), point (0, y - 31, z), 16 * mm, copper, 14);
      rod (
        dl, point (0, y, pivot), point (0, y + 45, pivot), 14 * mm, brass, 12);
      rod (dl,
           point (0, y + 14, pivot),
           point (0, y + 29, pivot),
           20 * mm,
           zinc,
           6);
      if (!sink) {
        rod (dl, point (0, y - 34, z), point (0, y - 49, z), 20 * mm, brass, 8);
        rod (dl, point (0, y - 48, z), point (0, y - 58, z), 15 * mm, zinc);
        rod (dl, point (0, y - 51, z), point (0, y - 54, z), 16 * mm, dark);
      }
      rod (dl, point (0, y - 58, z), point (0, y - 59, z), 10 * mm, dark);
    }

    void post (DrawList& dl, const Texture* materials, unsigned i) {
      const bool sink = i == 2;
      const int top = sink ? 1580 : 926;
      const int w = sink ? 116 : 80;
      const int z = sink ? -97 : -78;
      dl.material (.66f, .49f, .12f);
      rod (dl, point (0, -95, 0), point (0, 81, 0), 41 * mm, pewter);
      rod (dl, point (0, 46, 0), point (0, 56, 0), 49 * mm, zinc, 12);
      box (dl, 0, 81, 0, w + 14, 11, w + 14, pewter);
      timber (dl, materials, 0, (top + 88) / 2, 0, w, top - 88, w, pine);
      for (int side : { -1, 1 }) {
        dl.material (.62f, .48f, .05f);
        box (dl, side * (w / 2 + 3), 171, 0, 5, 186, w - 7, zinc);
        for (int level : { 126, 218 }) {
          rod (dl,
               point (side * (w / 2 + 5), level, 0),
               point (side * (w / 2 + 13), level, 0),
               13 * mm,
               iron,
               6);
        }
      }
      if (sink) {
        for (int p = 0; p < 2; ++p)
          timber (dl,
                  materials,
                  0,
                  top + 12 + 24 * p,
                  0,
                  184 + 42 * p,
                  23,
                  190 + 27 * p,
                  p ? timber_end : pine);
        dl.material (.73f, .47f, .048f);
        for (int x : { -37, 37 })
          rod (
            dl, point (x, top + 46, 27), point (x, top + 50, 27), 6 * mm, zinc);
        // Faint checks and a pair of knots on the face of the post.
        for (int y : { 581, 1316 }) {
          rod (dl, point (19, y, 58), point (19, y, 59), 12 * mm, timber_end);
          rod (dl, point (19, y, 59), point (19, y, 60), 6 * mm, iron);
          rod (dl,
               point (19, y, 58),
               point (23, y + 60, 58),
               1 * mm,
               timber_end,
               4);
        }
      }
      const auto start = sink ? 362 : 294;
      dl.material (.06f, .60f, .072f);
      rod (dl, point (0, -24, z), point (0, start, z), 16 * mm, pipe);
      socket (dl, 0, start, z);
      dl.material (.73f, .37f, .14f);
      const auto y = height[i] + 58;
      rod (dl, point (0, start + 59, z), point (0, y, z), 12 * mm, copper);
      rod (dl, point (0, y - 30, z), point (0, y + 9, z), 17 * mm, copper);
      rod (dl, point (0, y, z - 7), point (0, y, z + 22), 17 * mm, copper);
      rod (dl,
           point (0, start + 55, z),
           point (0, start + 86, z),
           21 * mm,
           brass,
           6);
      for (int high : { start + 146, y - 120 }) {
        box (dl, 0, high, z, 49, 12, 32, zinc);
        for (int s : { -1, 1 })
          rod (dl,
               point (s * 19, high, z),
               point (s * 19, high, -w / 2),
               5 * mm,
               pewter);
      }
      faucet (dl, i);
    }

    // The crate has an open top. Two hand holes at each end and the
    // reinforcing ribs sit clear of the actual volume used for the water.
    void crate (DrawList& dl) {
      constexpr DisplayColor green (.083f, .267f, .212f);
      constexpr DisplayColor edge (.129f, .336f, .278f);
      constexpr DisplayColor inner (.071f, .207f, .189f);
      dl.material (.032f, .503f, .20f);
      box (dl, 0, -280, 0, 586, 12, 386, inner);
      for (int s : { -1, 1 }) {
        box (dl, 0, -171, s * 188, 580, 207, 11, green);
        box (dl, s * 288, -171, 0, 11, 207, 367, green);
        for (int y : { -8, -67, -263 }) {
          box (dl, 0, y, s * 192, 600, 15, 16, edge);
          box (dl, s * 292, y, 0, 16, 15, 381, edge);
        }
        box (dl, 0, -38, s * 188, 228, 48, 11, green);
        box (dl, s * 288, -38, 0, 11, 48, 123, green);
        for (int t : { -1, 1 }) {
          box (dl, t * 257, -38, s * 188, 62, 48, 11, green);
          box (dl, s * 288, -38, t * 172, 11, 48, 40, green);
          box (dl, t * 282, -144, s * 193, 12, 274, 13, edge);
          box (dl, t * 293, -144, s * 177, 13, 274, 11, edge);
        }
        for (int j : { -220, -108, 0, 108, 220 })
          box (dl, j, -61, s * 194, 7, 101, 12, edge);
        for (int j : { -150, -61, 61, 150 })
          box (dl, s * 294, -61, j, 12, 101, 7, edge);
      }
    }

    // The caged black IBC stands on the left end of a much older timber
    // table. Its outlet and cap are independent of the mains-fed hose tap.
    void tank (DrawList& dl) {
      constexpr DisplayColor black (.076f, .084f, .11f);
      dl.material (.048f, .525f, .10f);
      box (dl, 0, 938, 0, 1048, 132, 1200, dark);
      for (int x : { -314, 314 }) {
        box (dl, x, 934, 0, 226, 76, 1201, iron);
        box (dl, x, 937, 0, 198, 66, 1205, black);
      }
      box (dl, 0, 1490, 0, 954, 908, 1135, black);
      box (dl, 0, 1490, 0, 1008, 911, 1079, black);
      for (int s : { -1, 1 })
        for (int t : { -1, 1 })
          rod (dl,
               point (s * 474, 1034, t * 538),
               point (s * 474, 1945, t * 538),
               30 * mm,
               black,
               12);
      box (dl, 0, 1488, 0, 978, 983, 1103, black);
      box (dl, 0, 1493, 0, 884, 1019, 995, black);
      rod (dl, point (0, 1988, 0), point (0, 2019, 0), 138 * mm, iron, 22);
      rod (dl,
           point (0, 2014, 0),
           point (0, 2073, 0),
           121 * mm,
           DisplayColor (.404f, .113f, .102f),
           24);

      dl.material (.63f, .41f, .09f);
      for (int s : { -1, 1 }) {
        for (int x = -4; x <= 4; ++x)
          rod (dl,
               point (x * 129, 982, s * 580),
               point (x * 129, 1964, s * 580),
               9 * mm,
               zinc,
               7);
        for (int z = -4; z <= 4; ++z)
          rod (dl,
               point (s * 515, 982, z * 145),
               point (s * 515, 1964, z * 145),
               9 * mm,
               zinc,
               7);
        for (int r = 0; r <= 5; ++r) {
          int y = 997 + r * 193;
          rod (dl,
               point (-518, y, s * 589),
               point (518, y, s * 589),
               10 * mm,
               pewter,
               8);
          rod (dl,
               point (s * 523, y, -582),
               point (s * 523, y, 582),
               10 * mm,
               zinc,
               8);
        }
        rod (dl,
             point (s * 517, 1964, -580),
             point (s * 472, 1998, -517),
             10 * mm,
             zinc,
             8);
        rod (dl,
             point (s * 517, 1964, 580),
             point (s * 472, 1998, 517),
             10 * mm,
             zinc,
             8);
        rod (dl,
             point (-472, 1998, s * 517),
             point (472, 1998, s * 517),
             10 * mm,
             zinc,
             8);
        rod (dl,
             point (s * 240, 2014, -517),
             point (s * 240, 2014, 517),
             9 * mm,
             zinc,
             8);
      }
      box (dl, -193, 1497, 592, 323, 214, 11, pewter);
      box (dl, -194, 1502, 599, 214, 103, 7, zinc);
      for (int j = 0; j < 7; ++j)
        box (dl, -254, 1464 + j * 11, 604, 67 + 11 * (j % 3), 4, 2, iron);
      box (dl, 286, 1861, 572, 165, 73, 9, zinc);
      rod (dl, point (0, 1048, 563), point (0, 1048, 658), 46 * mm, iron, 10);
      rod (dl, point (0, 1048, 623), point (0, 1048, 649), 62 * mm, pipe, 12);
      rod (dl, point (0, 1048, 638), point (0, 1048, 663), 35 * mm, zinc, 14);
      rod (dl, point (0, 1048, 660), point (0, 1048, 666), 26 * mm, dark, 14);
    }

    constexpr DisplayColor board (.599f, .484f, .353f);

    void workbench (DrawList& dl, const Texture* materials) {
      constexpr DisplayColor weathered (.486f, .416f, .327f);
      for (int s : { -1, 1 }) {
        for (int x : { -890, -45, 930 })
          timber (dl, materials, x, 350, s * 484, 83, 918, 87, weathered);
        timber (dl, materials, 0, 746, s * 534, 2048, 143, 45, board);
        timber (dl, materials, 0, 308, s * 463, 1921, 116, 43, weathered);
        for (int x : { -930, 3, 945 }) {
          timber (dl, materials, x, 735, 0, 74, 164, 1196, weathered);
          rod (dl,
               point (x, 748, s * 549),
               point (x, 748, s * 565),
               13 * mm,
               iron,
               6);
        }
      }
      for (int j = 0; j < 8; ++j)
        timber (dl,
                materials,
                0,
                845,
                j * 152 - 532,
                2091 + (j * 73) % 51,
                54,
                143,
                j % 3 ? board : weathered);
      for (int j = 0; j < 4; ++j)
        timber (dl, materials, 0, 356, 124 * j - 122, 1921, 41, 118, weathered);
      dl.push ();
      dl.translate (point (-339, 0, 0));
      tank (dl);
      dl.pop ();
    }

    void bench_tap (DrawList& dl) {
      // A pipe climbs the concrete, turns back and clips to the right
      // edge of the worktop. Leave the regulator within arm's reach.
      dl.material (.04f, .59f, .026f);
      auto segment = [&] (position_t a, position_t b) {
        rod (dl, a, b, 16 * mm, pipe, 11);
      };
      auto last = point (-997, 0, -875);
      for (auto p : { point (-997, 384, -852),
                      point (-954, 741, -837),
                      point (-942, 876, -812),
                      point (-810, 936, -788),
                      point (572, 957, -749),
                      point (784, 902, -741),
                      point (974, 876, -659),
                      point (1077, 770, -539),
                      point (1077, 645, -341),
                      point (1077, 628, 539),
                      point (1004, 626, 604),
                      point (842, 629, 604),
                      point (842, 770, 604) }) {
        segment (last, p);
        last = p;
      }
      for (int x : { -610, 210, 542 })
        rod (dl, point (x, 914, -818), point (x, 975, -744), 9 * mm, zinc, 7);
      box (dl, 842, 755, 603, 80, 254, 64, board);
      socket (dl, 842, 644, 604);
      for (int z : { -239, 356 })
        rod (dl,
             point (1077, 626, z - 13),
             point (1077, 626, z + 14),
             20 * mm,
             zinc,
             10);
      dl.push ();
      dl.translate (point (842, 0, 686));
      faucet (dl, 1);
      dl.pop ();
    }

    void street (DrawList& dl) {
      dl.material (.49f, .65f, .059f);
      rod (dl, point (0, -84, 0), point (0, 11, 0), 249 * mm, iron, 40);
      rod (dl, point (0, 9, 0), point (0, 16, 0), 239 * mm, pewter, 40);
      rod (dl, point (0, 15, 0), point (0, 19, 0), 224 * mm, dark, 40);
      for (int s : { -1, 1 }) {
        box (dl, s * 82, 13, -217, 29, 39, 39, iron);
        rod (dl,
             point (s * 107, 25, -219),
             point (s * 70, 25, -219),
             11 * mm,
             zinc);
      }
    }

    void rack (DrawList& dl) {
      dl.material (.67f, .515f, .08f);
      box (dl, 0, 130, -125, 174, 291, 26, iron);
      for (int x : { -57, 57 }) {
        for (int y : { 56, 242 })
          rod (dl, point (x, y, -137), point (x, y, -104), 11 * mm, zinc, 6);
        rod (dl, point (x, 183, -119), point (x, 183, 103), 13 * mm, zinc);
        rod (dl, point (x, 173, 103), point (x, 244, 103), 12 * mm, iron);
      }
    }
  }

  Waterworks::Waterworks (unsigned count, WaterService config)
      : service (config), m_size (count) {
    if (count > max_taps || (service.sink && *service.sink >= count))
      throw std::invalid_argument ("Invalid tap configuration");
    if (!(service.hose_length >= 5.f * u::m &&
          service.hose_length <= 50.f * u::m))
      throw std::invalid_argument ("Use a hose between 5 and 50 m");
  }

  HosePost::HosePost (SiteFrame base)
      : rack (plumbing::mount (base, -155, 748, 95)),
        tap (plumbing::tap (plumbing::mount (base, 302, 0, 0), 0)) {}

  Waterworks hose_posts (std::span<const SiteFrame> posts, meters_t length) {
    if (posts.size () > Waterworks::max_taps)
      throw std::invalid_argument ("Up to four hose posts fit one service");
    Waterworks w (unsigned (posts.size ()), { .hose_length = length });
    for (unsigned i = 0; i < posts.size (); ++i) {
      const HosePost post (posts[i]);
      w.taps ()[i] = post.tap;
      if (i == 0)
        w.rack = post.rack;
    }
    return w;
  }

  void draw_hose_post (render::DrawList& dl, const render::Texture* materials) {
    using namespace plumbing;
    const HosePost assembly ({});
    enter (dl, assembly.tap.base, {});
    post (dl, materials, 0);
    dl.pop ();
    // A timber upright and two braces support the same storage hook
    // as the wall-mounted one. The coupling faces the operator too.
    timber (dl, materials, -155, 526, -88, 98, 1146, 90, pine);
    for (int y : { 250, 704 })
      timber (dl, materials, 76, y, -63, 524, 72, 46, timber_end);
    enter (dl, assembly.rack, {});
    rack (dl);
    dl.pop ();
  }

  Waterworks waterworks (const KalnaSite& k, WaterGround ground) {
    using namespace plumbing;
    auto footing = [&] (RigaFrame f) {
      const auto p = plan (f.at);
      f.at = at_height (p, ground (p));
      return f;
    };
    Waterworks w (3, yard_service);
    // The exact buried route is unknown. Put the cover inside the west
    // gatepost, off the through path, with space to kneel on its east.
    w.well = footing (mount (k.gate, -2790, 0, -2640));
    w.well.forward = k.plot.across ();
    w.valve = offset (w.well, 0, -290, 0);
    const auto box = yard::room (k, yard::store);
    w.rack = { offset (box, 2420, 1395, 1024), -box.forward };
    // The first fitting sits in the gap between the two boxes.
    auto garden = footing (mount (k.beds, -1340, 0, 271));
    garden.forward = k.plot.forward;
    w.taps ()[0] = tap (garden, 0);
    w.table = footing (mount (k.platforms, -3940, 0, 1316));
    w.taps ()[1] = tap (mount (w.table, 842, 0, 686), 1);

    // In the standing kit "workbench" is the three-legged outdoor
    // kitchen. The measured top is 774 mm above its own footing.
    auto sink = yard::turned (k.workbench, (.5f * PI - .048f) * u::rad);
    sink = mount (sink, 941, 0, -465);
    w.taps ()[2] = tap (sink, 2);
    w.basin = mount (sink, 0, 1062, 534);
    return w;
  }

  SupplyLines supply_lines (const KalnaSite& k, WaterGround ground) {
    using namespace plumbing;
    const auto& w = k.water;
    SupplyLines runs;
    const auto level = [&] (position_t at) {
      const auto p = plan (at);
      return at_height (p, ground (p) + 22 * mm);
    };
    const auto yard = [&] (int x, int z) {
      return level (offset (k.plot, x, 0, z));
    };
    // Sweep from the cover to the west edge. Leave small bends where
    // the flexible black service tube passes the loo and store.
    const auto front = yard (-7520, 9670);
    const auto rear = level (offset (w.taps ()[2].base, 0, 0, -97));
    runs[0] = { w.well.at,
                level (offset (w.well, 0, -46, -460)),
                yard (-4290, 30030),
                yard (-6250, 29080),
                yard (-7200, 27020),
                yard (-7390, 20880),
                yard (-7220, 15440),
                front,
                yard (-7570, 5040),
                yard (-7830, 1800),
                yard (-8050, -1630),
                yard (-8290, -3330),
                yard (-8700, -3760),
                yard (-8950, -4280),
                yard (-9180, -5620),
                yard (-9070, -7190),
                yard (-8890, -8260),
                level (offset (k.workbench, -593, 0, 556)),
                rear,
                yard (-8750, -12860),
                yard (-8600, -14250),
                yard (-8380, -15490),
                yard (-8090, -16410),
                level (offset (w.table, -997, 0, -875)) };
    const auto& tap = w.taps ()[0].base;
    runs[1] = { front,
                yard (-6980, 9670),
                yard (-5080, 9430),
                yard (-3910, 9420),
                level (offset (tap, 0, 0, -78)) };
    runs[2] = { rear, offset (w.taps ()[2].base, 0, 302, -97) };
    return runs;
  }

  void draw_waterworks (render::DrawList& dl,
                        const KalnaSite& k,
                        WaterGround ground,
                        const render::Texture* materials,
                        WaterFurniture furniture) {
    using namespace plumbing;
    if (!k.water.installed ())
      return;
    const auto at = k.plot.at;
    const auto& w = k.water;
    dl.lit (true);
    dl.fogged (true);
    enter (dl, w.well, at);
    street (dl);
    dl.pop ();
    enter (dl, w.rack, at);
    rack (dl);
    dl.pop ();
    enter (dl, w.basin, at);
    crate (dl);
    dl.pop ();
    enter (dl, w.table, at);
    if (furniture.workbench)
      workbench (dl, materials);
    bench_tap (dl);
    dl.pop ();
    for (unsigned i : { 0u, 2u }) {
      enter (dl, w.taps ()[i].base, at);
      post (dl, materials, i);
      dl.pop ();
    }
    // Drape long runs at quarter-metre intervals over the same soil
    // that supports the player. A narrow blue extrusion stripe runs
    // along the back of the pipe.
    dl.material (.04f, .59f, .17f);
    const auto runs = supply_lines (k, ground);
    for (const auto& run : runs) {
      auto a = run.front ();
      for (std::size_t j = 1; j < run.size (); ++j) {
        const auto start = plan (run[j - 1]), end = plan (run[j]);
        const int steps =
          std::max (1,
                    int (std::ceil (
                      scalar_value ((end - start).magnitude () / (250 * mm)))));
        for (int i = 1; i <= steps; ++i) {
          const auto p = start + (end - start) * (float (i) / steps);
          const auto b =
            i == steps ? run[j] : at_height (p, ground (p) + 22 * mm);
          const auto u = relative (a, at), v = relative (b, at);
          rod (dl, u, v, 16 * mm, pipe, 9);
          rod (dl,
               at_height (plan (u), y_of (u) + 15 * mm),
               at_height (plan (v), y_of (v) + 15 * mm),
               2 * mm,
               blue,
               4);
          a = b;
        }
      }
    }
  }
}
