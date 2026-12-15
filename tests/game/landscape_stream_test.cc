#include <moppe/game/landscape_stream.hh>

#include <tests/test.hh>

#include <atomic>
#include <map>
#include <stdexcept>
#include <thread>

MOPPE_TEST (a_frame_joins_all_tile_jobs_on_exit_and_reports_worker_errors) {
  moppe::FrameWorkers workers;
  std::atomic_int calls = 0;
  {
    moppe::FrameWorkers::Batch batch (workers);
    for (int i = 0; i < 12; ++i)
      batch.submit ([&] { ++calls; });
    // Like a drawable that never arrived, leave without calling finish.
  }
  MOPPE_CHECK (calls == 12);
  bool failed = false;
  try {
    moppe::FrameWorkers::Batch batch (workers);
    batch.submit ([&] { ++calls; });
    batch.submit ([] { throw std::runtime_error ("tile"); });
    batch.finish ();
  } catch (const std::runtime_error&) {
    failed = true;
  }
  MOPPE_CHECK (failed && calls == 13);
  moppe::FrameWorkers::Batch next (workers);
  next.submit ([&] { ++calls; });
  next.finish ();
  MOPPE_CHECK (calls == 14);
}

MOPPE_TEST (streamed_tiles_reject_stale_work_and_keep_near_collisions_live) {
  using namespace moppe;
  using namespace moppe::game;
  using Fine = terrain::FineTerrainSnapshot;
  const terrain::TerrainDomain domain (512, 512, 1.f * u::m, 1.f * u::m);
  Fine window (domain);
  window.has_origin = true;
  window.tiles_x = window.tiles_z = window.window_x = window.window_z = 8;
  const auto tile =
    std::make_shared<const std::vector<terrain::SurfaceElevation>> (
      Fine::tile_fine * Fine::tile_fine,
      terrain::surface_elevation_point (10.f * u::m));
  LandscapeStream<int> stream;
  stream.reset ({
    .columns = 8,
    .rows = 8,
    .width = domain.period_x (),
    .depth = domain.period_z (),
    .visual_load = 96.f * u::m,
    .visual_evict = 96.f * u::m,
    .collision_load = 96.f * u::m,
    .collision_evict = 96.f * u::m,
    .spawn_collision = 96.f * u::m,
    .cut_visual = 96.f * u::m,
    .keep_hosts = true,
  });
  const auto origin = position (Vec3 (32, 0, 32));
  const auto far = position (Vec3 (288, 0, 32));
  const auto side = position (Vec3 (32, 0, 288));
  mov::TrunkField obstacles;
  obstacles.set_trunks ({},
                        plan_extent (domain.period_x (), domain.period_z ()));
  const auto caller = std::this_thread::get_id ();
  std::atomic_int plans = 0;
  std::map<std::pair<int, int>, int> uploaded;
  FrameWorkers workers;
  const auto tick =
    [&] (position_t camera, position_t player, bool cut = false) {
      FrameWorkers::Batch batch (workers);
      stream.update (
        camera,
        player,
        std::make_shared<const Fine> (window),
        cut,
        obstacles,
        &batch,
        [&] (int,
             int,
             std::vector<int>& out,
             std::vector<mov::Trunk>*,
             const Fine* fine) {
          ++plans;
          out.push_back (static_cast<int> (fine->revision));
        },
        [&] (int x, int z, const std::vector<int>& data) {
          MOPPE_CHECK (std::this_thread::get_id () == caller);
          uploaded[{ x, z }] = data.at (0);
        },
        [&] (int x, int z) { uploaded.erase ({ x, z }); });
      batch.finish ();
      return batch.parallel ();
    };
  tick (origin, origin);
  MOPPE_CHECK (stream.collidable () == 9 && stream.visible () == 9);
  MOPPE_CHECK (plans == 9 && stream.count () == 9);
  MOPPE_CHECK (stream.hosts (7, 0, {}) != nullptr);
  tick (origin, origin);
  MOPPE_CHECK (plans == 9);
  // Only the camera moved. Its outer visual jobs may wait one frame.
  const bool deferred = tick (far, origin);
  MOPPE_CHECK (stream.collidable () == 9);
  if (deferred)
    MOPPE_CHECK (uploaded.empty ());
  window.slots[4] = { 4, 0, tile, ++window.revision };
  if (deferred) {
    tick (far, origin);
    MOPPE_CHECK (uploaded.empty ());
  }
  for (int i = 0; i < 8; ++i)
    tick (far, origin);
  MOPPE_CHECK (uploaded.size () == 9);
  for (const auto& [key, version] : uploaded)
    MOPPE_CHECK (version == 1);

  // Turning back before publication must not resurrect old tiles.
  tick (origin, origin);
  tick (side, far, true);
  MOPPE_CHECK (stream.collidable () == 9 && stream.visible () == 9);
  for (const auto& [key, version] : uploaded)
    MOPPE_CHECK (key.second >= 3 && key.second <= 5);
  const auto signature = fine_ground_signature (&window, 8, 8, 4, 0);
  MOPPE_CHECK (stream.hosts (4, 0, signature) != nullptr);
  MOPPE_CHECK (stream.hosts (0, 0, {}) == nullptr);
  const int settled = plans;
  for (int i = 0; i < 10; ++i)
    tick (side, far);
  MOPPE_CHECK (plans == settled);
}

MOPPE_TEST (a_camera_jump_primes_only_the_missing_foreground) {
  using namespace moppe;
  using namespace moppe::game;
  LandscapeStream<int> stream;
  constexpr auto side = 4096.f * u::m;
  stream.reset ({
    .columns = 32,
    .rows = 32,
    .width = side,
    .depth = side,
    .visual_load = 512.f * u::m,
    .visual_evict = 640.f * u::m,
    .collision_load = 128.f * u::m,
    .collision_evict = 128.f * u::m,
    .spawn_collision = 128.f * u::m,
    .cut_visual = 512.f * u::m,
    .camera_jump = 192.f * u::m,
  });
  const auto player = position (Vec3 (64, 0, 64));
  const auto remote = position (Vec3 (2112, 0, 2112));
  mov::TrunkField obstacles;
  obstacles.set_trunks ({}, plan_extent (side, side));
  auto tick = [&] (position_t camera) {
    stream.update (
      camera,
      player,
      nullptr,
      false,
      obstacles,
      nullptr,
      [] (int, int, auto&, auto*, const auto*) {},
      [] (int, int, const auto&) {},
      [] (int, int) {});
  };
  tick (player);
  const auto collisions = stream.collidable ();
  tick (remote);
  MOPPE_CHECK (stream.visible () == 9);
  MOPPE_CHECK (stream.collidable () == collisions);
  tick (remote);
  MOPPE_CHECK (stream.visible () == 11);
}
