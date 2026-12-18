#include <moppe/renderer/core/motion_history.hh>

#include <tests/test.hh>

#include <array>
#include <memory>

namespace moppe::nhal::core {
  MOPPE_TEST (all_draws_of_an_actor_see_the_same_previous_pose) {
    MotionHistory<meters_t> poses;
    const auto write = [&] (std::uint64_t id, meters_t x) {
      auto [previous, current] = poses.record (id);
      current = x;
      return previous;
    };
    MOPPE_CHECK (!write (1, 21.f * u::m));
    MOPPE_CHECK (!write (1, 22.f * u::m));
    poses.advance ();
    const auto* previous = write (1, 23.f * u::m);
    MOPPE_CHECK (previous && *previous == 22.f * u::m);
    for (unsigned i = 2; i < 500; ++i)
      MOPPE_CHECK (!write (i, 7.f * u::m));
    MOPPE_CHECK (write (1, 24.f * u::m) == previous);
    MOPPE_CHECK (*previous == 22.f * u::m);
    poses.advance ();
    previous = write (1, 25.f * u::m);
    MOPPE_CHECK (previous && *previous == 24.f * u::m);
    poses.advance ();
    poses.advance ();
    MOPPE_CHECK (!write (1, 26.f * u::m));
    poses.advance ();
    poses.clear ();
    MOPPE_CHECK (!write (1, 27.f * u::m));
  }

  MOPPE_TEST (a_missing_actor_releases_both_samples) {
    MotionHistory<std::shared_ptr<int>> stream;
    std::weak_ptr<int> first, second;
    first = stream.record (42).current = std::make_shared<int> (1);
    stream.advance ();
    second = stream.record (42).current = std::make_shared<int> (2);
    stream.advance ();
    MOPPE_CHECK (!first.expired () && !second.expired ());
    stream.advance ();
    MOPPE_CHECK (first.expired () && second.expired ());
  }

  MOPPE_TEST (stream_motion_follows_the_origin_and_stops_at_layout_changes) {
    std::array<render::Vertex, 3> points {};
    points[2].px = .3f;
    points[2].py = -.8f;
    points[2].pz = 1.25f;
    points[2].nx = 1.f;
    render::DeformedMesh mesh {
      points, {}, {}, position (Vec3 (31000, 2, 0)), 4
    };
    MotionHistory<MotionStream> stream;
    auto& first = stream.record (7).current;
    first.capture (mesh);
    const auto* storage = first.positions.data ();
    stream.advance ();
    mesh.origin = position (Vec3 (31002, 2, 0));
    points[2].px = -1.7f;
    auto [before, now] = stream.record (7);
    MOPPE_CHECK (before && before->matches (mesh));
    now.capture (mesh);
    MOPPE_CHECK (x_of (before->origin) == 31000.f * u::m);
    MOPPE_CHECK (before->positions[2] ==
                 (MotionStream::Offset { .3f, -.8f, 1.25f }));
    MOPPE_CHECK (now.positions[2][0] == -1.7f);
    mesh.variant = 5;
    MOPPE_CHECK (!before->matches (mesh));
    mesh.variant = 4;
    mesh.vertices = mesh.vertices.first (2);
    MOPPE_CHECK (!before->matches (mesh));
    stream.advance ();
    auto& next = stream.record (7).current;
    next.capture (mesh);
    MOPPE_CHECK (next.positions.data () == storage);
  }
}
