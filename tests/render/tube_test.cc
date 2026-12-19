#include <moppe/render/draw.hh>
#include <moppe/render/tube.hh>

#include <tests/test.hh>

#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace moppe::render {
  namespace {
    void check_faces (const DrawList& list) {
      const auto& verts = list.vertices ();
      MOPPE_CHECK (verts.size () % 3 == 0);
      auto point = [] (const Vertex& v) { return Vec3 (v.px, v.py, v.pz); };
      for (std::size_t i = 0; i < verts.size (); i += 3) {
        const auto a = point (verts[i]);
        const auto b = point (verts[i + 1]);
        const auto c = point (verts[i + 2]);
        const auto face = cross (b - a, c - a);
        for (std::size_t j = i; j < i + 3; ++j) {
          const auto& v = verts[j];
          const auto n = Vec3 (v.nx, v.ny, v.nz);
          MOPPE_CHECK_NEAR (length (n), 1.f, .0001f);
          MOPPE_CHECK (dot (face, n) > 0.f);
        }
      }
    }
  }

  MOPPE_TEST (tube_faces_match_their_normals_on_stems_and_tapered_logs) {
    DrawList dl;
    const auto at = position (Vec3 (8, 1, 4));
    for (const int sides : { 3, 5, 8, 32, 33 }) {
      for (auto cap : { Caps::none, Caps::start, Caps::end, Caps::both }) {
        dl.clear (at);
        dl.begin (Prim::Triangles);
        dl.color (DisplayColor (1, 0, 0));
        tube (dl, at, at, 2.f * u::m, sides);
        tube (dl,
              at,
              position (Vec3 (8, 3, 4)),
              { .5f * u::m, .23f * u::m, sides, cap, DisplayColor (0, 1, 0) });
        dl.end ();
        const unsigned ends = cap == Caps::none ? 0 : cap == Caps::both ? 2 : 1;
        MOPPE_CHECK (dl.vertices ().size () == 3 * sides * (2 + ends));
        MOPPE_CHECK (dl.vertices ().front ().color.r == 255);
        MOPPE_CHECK (dl.vertices ().back ().color.g == (ends ? 255 : 0));
        check_faces (dl);
      }
    }
  }

  MOPPE_TEST (cord_follows_a_long_striped_hose_without_wrapping_indices) {
    DrawList dl;
    dl.color (DisplayColor (0, 1, 0));
    constexpr std::size_t count = 8200;
    std::size_t called = 0;
    cord (dl,
          { .1f * u::m, 8, DisplayColor (1, 0, 0) },
          count,
          [&] (std::size_t i) {
            MOPPE_CHECK (i == called++);
            return displacement ({}, {}, float (i) * .125f * u::m);
          });
    MOPPE_CHECK (called == count && dl.runs ().size () == 1);
    const auto& vertices = dl.vertices ();
    MOPPE_CHECK (vertices.size () == (count - 1) * 8 * 6);
    for (std::size_t i = 0; i < count - 1; ++i) {
      const auto& stripe = vertices[i * 8 * 6];
      MOPPE_CHECK (stripe.color.r == 255);
      MOPPE_CHECK (vertices[i * 8 * 6 + 1].color.g == 255);
      MOPPE_CHECK_NEAR (stripe.pz, i * .125f, .0001f);
    }
    check_faces (dl);
  }

  MOPPE_TEST (cord_has_a_frame_at_coincident_nodes_and_a_vertical_turn) {
    const displacement_t points[] = { {},
                                      {},
                                      displacement ({}, 1.f * u::m, {}),
                                      displacement ({}, 1.f * u::m, {}),
                                      {},
                                      {} };
    DrawList dl;
    auto at = [&] (std::size_t i) { return points[i]; };
    cord (dl, { .1f * u::m, 5 }, 1, at);
    MOPPE_CHECK (dl.empty ());
    cord (dl, { .1f * u::m, 5 }, std::size (points), at);
    MOPPE_CHECK (!dl.empty ());
    for (const auto& v : dl.vertices ()) {
      MOPPE_CHECK (std::isfinite (v.px + v.py + v.pz));
      MOPPE_CHECK_NEAR (length (Vec3 (v.nx, v.ny, v.nz)), 1.f, .0001f);
    }
    bool refused = false;
    try {
      cord (dl, { .1f * u::m, 33 }, std::size (points), at);
    } catch (const std::invalid_argument&) {
      refused = true;
    }
    MOPPE_CHECK (refused);
  }
}
