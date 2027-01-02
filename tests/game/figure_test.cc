#include <moppe/game/bike_model.hh>
#include <moppe/game/boarding.hh>
#include <moppe/game/caddy_render.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/helicopter_model.hh>
#include <moppe/game/helicopter_render.hh>
#include <moppe/game/jeep_model.hh>
#include <moppe/game/jeep_render.hh>
#include <moppe/game/mountain_bike_model.hh>
#include <moppe/game/pickup_model.hh>
#include <moppe/game/pickup_render.hh>
#include <moppe/game/police_car_model.hh>
#include <moppe/game/police_car_render.hh>
#include <moppe/game/rally_car_model.hh>
#include <moppe/game/rally_car_render.hh>
#include <moppe/game/vehicle_render.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/caddy_model.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/figure_detail.hh>
#include <moppe/shared/hiker_model.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <string_view>

using namespace moppe;

namespace {
  Vec3 rest_point (std::size_t i) {
    const auto& p = game::figure::vertices ()[i].position;
    return Vec3 (p[0], p[1], p[2]);
  }

  // The worst ratio of a skinned triangle edge to its rest length, over
  // edges long enough to measure.
  scale_factor_t worst_stretch (const std::vector<Vec3>& points) {
    scale_factor_t worst {};
    for (const auto& t : game::figure::triangles ())
      for (int e = 0; e < 3; ++e) {
        const std::size_t a = t.vertex[e], b = t.vertex[(e + 1) % 3];
        const auto rest =
          displacement (rest_point (a) - rest_point (b)).magnitude ();
        if (rest > .001f * u::m) {
          const auto posed = displacement (points[a] - points[b]).magnitude ();
          worst =
            std::max (worst, scalar_value (posed / rest) * scale_factor[one]);
        }
      }
    return worst;
  }

  // How far apart two joints are, in metres.
  float apart (const position_t& a, const position_t& b) {
    return length ((a - b).numerical_value_in (si::metre));
  }
}

MOPPE_TEST (figure_rest_pose_reproduces_the_rest_mesh) {
  // The standing pose is close to the rig's rest pose, so nothing moves
  // far and nothing tears.
  game::WalkerPose walker;
  walker.position = position (Vec3 (3, 2, 1));
  std::vector<Vec3> points, normals;
  game::figure::skin (game::pose_avatar (walker, 0.0f * u::s), points, normals);
  MOPPE_CHECK (points.size () == game::figure::vertices ().size ());
  MOPPE_CHECK (worst_stretch (points) < 1.3f * scale_factor[one]);
}

MOPPE_TEST (figure_keeps_facial_detail_far_from_the_origin) {
  // At 36 km, adding a cheek or eyelid to a world coordinate in
  // single precision rounds it to a multiple of almost four mm.
  // Compare the face relative to its first corner in both places.
  // Enable all pieces that precede the face in the index buffer.
  game::AvatarCustomization style;
  style.neckerchief = game::Neckerchief::Ember;
  const game::figure::ScopedAvatar guard (&style);
  const auto face = [] (const Vec3& at) {
    game::WalkerPose w;
    w.position = position (at);
    w.heading = unit_direction (Vec3 (.6f, 0, .8f));
    render::DrawList dl;
    dl.clear (position (at + Vec3 (0, 1, 1)));
    game::figure::draw (dl, game::pose_avatar (w, 0.f * u::s));
    std::vector<Vec3> result;
    for (const auto& part : { game::hiker_model::eyes,
                              game::hiker_model::pupils,
                              game::hiker_model::lids,
                              game::hiker_model::expression,
                              game::hiker_model::jaw })
      for (auto i = 0u; i < part.triangle_count * 3; ++i) {
        const auto& v = dl.vertices ().at (part.first_triangle * 3 + i);
        result.emplace_back (v.px, v.py, v.pz);
      }
    return result;
  };
  const auto near = face (Vec3 (0, 0, 0));
  const auto far = face (Vec3 (36726, 900, 35508));
  MOPPE_CHECK (!near.empty () && near.size () == far.size ());
  for (std::size_t i = 1; i < near.size (); ++i)
    MOPPE_CHECK (length ((near[i] - near[0]) - (far[i] - far[0])) < 1e-5f);
}

MOPPE_TEST (the_lid_covers_combinations_of_glance_and_head_turn) {
  namespace model = game::hiker_model;
  auto k = game::pose_avatar (game::WalkerPose {}, 0.f * u::s);
  k.eyes_closed = 1.f * blend_weight[one];
  std::vector<Vec3> limit, farther, normals;
  for (const int side : { -1, 1 }) {
    k.eyes_aside = side * .008f * u::m;
    game::figure::skin (k, limit, normals);
    k.eyes_aside = side * .0105f * u::m;
    game::figure::skin (k, farther, normals);
    const auto& pupils = model::pupils;
    for (auto i = pupils.first_vertex;
         i < pupils.first_vertex + pupils.vertex_count;
         ++i)
      MOPPE_CHECK (length2 (limit[i] - farther[i]) < 1e-12f);
  }
}

MOPPE_TEST (figure_closes_the_lids_and_carries_the_beard_with_the_jaw) {
  // The actual shape runs in the exported mesh. Blinking must leave
  // the gaze intact. A spoon lowers the jaw under the same head pose.
  namespace model = game::hiker_model;
  auto k = game::pose_avatar (game::WalkerPose {}, 0.f * u::s);
  k.eyes_aside = .008f * u::m;
  std::vector<Vec3> rest, posed, normals;
  game::figure::skin (k, rest, normals);
  const auto drop = [&] (const auto& part) {
    meters_t most {};
    for (auto i = part.first_vertex; i < part.first_vertex + part.vertex_count;
         ++i) {
      const auto shift = rest[i] - posed[i];
      most = std::max (most, dot (shift, direction_value (k.head_up)) * u::m);
    }
    return most;
  };

  k.eyes_closed = 1.f * blend_weight[one];
  game::figure::skin (k, posed, normals);
  MOPPE_CHECK (drop (model::lids) > .007f * u::m);
  MOPPE_CHECK (drop (model::eyes) == meters_t {});
  MOPPE_CHECK (drop (model::pupils) == meters_t {});
  MOPPE_CHECK (drop (model::jaw) == meters_t {});

  k.eyes_closed = {};
  k.mouth_open = 1.f * blend_weight[one];
  game::figure::skin (k, posed, normals);
  MOPPE_CHECK (drop (model::lids) == meters_t {});
  MOPPE_CHECK (drop (model::jaw) > .010f * u::m);
  MOPPE_CHECK (drop (model::beard) > .010f * u::m);
  MOPPE_CHECK (drop (model::goatee) > .010f * u::m);
}

MOPPE_TEST (figure_keeps_the_collar_and_hair_tie_pinned_in_wind) {
  namespace model = game::hiker_model;
  auto k = game::pose_avatar (game::WalkerPose {}, 0.f * u::s);
  std::vector<Vec3> rest, posed, normals;
  game::figure::skin (k, rest, normals);
  k.hem_sway = displacement (Vec3 (.028f, .01f, 0));
  k.sleeve_sway[1] = displacement (Vec3 (0, .01f, .024f));
  k.hair_trail = displacement (Vec3 (.10f, .26f, -.30f));
  game::figure::skin (k, posed, normals);
  const auto drift = [&] (const auto& part, auto match) {
    meters_t most {};
    for (auto i = part.first_vertex; i < part.first_vertex + part.vertex_count;
         ++i) {
      if (match (rest_point (i)))
        most = std::max (most, length (posed[i] - rest[i]) * u::m);
      MOPPE_CHECK_NEAR (length (normals[i]), 1.f, .001f);
    }
    return most;
  };
  const auto all = [] (const Vec3&) { return true; };
  const auto collar = [] (const Vec3& p) { return p[1] > 1.30f; };
  const auto left = [] (const Vec3& p) { return p[0] < 0.f; };
  MOPPE_CHECK (drift (model::clothes, all) > .015f * u::m);
  MOPPE_CHECK (drift (model::clothes, collar) == meters_t {});
  MOPPE_CHECK (drift (model::arms, all) > .013f * u::m);
  MOPPE_CHECK (drift (model::arms, left) == meters_t {});
  MOPPE_CHECK (drift (model::fingers, all) == meters_t {});
  MOPPE_CHECK (drift (model::long_hair, all) == meters_t {});
  MOPPE_CHECK (drift (model::tresses, all) > .10f * u::m);
}

MOPPE_TEST (the_shirt_rides_over_each_raised_thigh) {
  namespace model = game::hiker_model;
  const auto& legs = model::legs;
  const auto denim = game::figure::triangles ().subspan (legs.first_triangle,
                                                         legs.triangle_count);
  std::vector<Vec3> points, normals;
  // Look down and back from the lower front edge of the shirt.
  // A positive ray hit means the shorts have broken the surface.
  const auto check = [&] (const game::AvatarSkeleton& k) {
    game::figure::skin (k, points, normals);
    const auto out =
      normalized (direction_value (k.forward) + direction_value (k.up));
    int hits = 0;
    const auto& shirt = model::clothes;
    for (auto i = shirt.first_vertex;
         i < shirt.first_vertex + shirt.vertex_count;
         ++i) {
      const auto q = position (rest_point (i));
      if (y_of (q) > .970f * u::m || z_of (q) < .095f * u::m)
        continue;
      for (const auto& tri : denim) {
        const auto a = points[tri.vertex[0]];
        const auto u = points[tri.vertex[1]] - a;
        const auto v = points[tri.vertex[2]] - a;
        const auto side = cross (out, v);
        const auto det = dot (u, side);
        if (std::abs (det) < 1e-8f)
          continue;
        const auto offset = points[i] - a;
        const auto s = dot (offset, side) / det;
        if (s < 0.f || s > 1.f)
          continue;
        const auto perp = cross (offset, u);
        const auto t = dot (out, perp) / det;
        if (t < 0.f || s + t > 1.f)
          continue;
        ++hits;
        MOPPE_CHECK (dot (v, perp) / det * u::m < -.0005f * u::m);
      }
    }
    MOPPE_CHECK (hits > 10);
  };
  game::WalkerPose w;
  check (game::pose_avatar (w, {}));
  for (int step = 0; step < 16; ++step) {
    w.stride_speed = 6.5f * u::m / u::s;
    w.velocity = velocity (direction_value (w.heading) * 6.5f);
    w.stride_phase = step / 16.f * proportion[one];
    auto k = game::pose_avatar (w, {});
    check (k);
    k.hem_sway = displacement (.019f * u::m, -.020f * u::m, -.018f * u::m);
    check (k);
  }
  game::PlaceRest rest { .kind = game::PlaceRest::Kind::bench };
  check (game::pose_place_rest (rest, {}, {}, {}));
  check (game::motocross_rider ({}, {}));
}

MOPPE_TEST (figure_long_hair_shows_only_the_tail_under_a_helmet) {
  namespace model = game::hiker_model;
  auto k = game::pose_avatar (game::WalkerPose {}, 0.f * u::s);
  game::AvatarCustomization style;
  const game::figure::ScopedAvatar wardrobe (&style);
  const auto corners = [&] (game::HairStyle cut) {
    render::DrawList dl;
    style.hairstyle = cut;
    game::figure::draw (dl, k);
    return dl.vertices ().size ();
  };
  using enum game::HairStyle;
  MOPPE_CHECK (
    corners (Long) + model::bun.triangle_count * 3 ==
    corners (Tied) +
      (model::long_hair.triangle_count + model::tresses.triangle_count) * 3);
  k.full_face_helmet = true;
  MOPPE_CHECK (corners (Long) ==
               corners (Tied) + model::tresses.triangle_count * 3);
  const game::figure::ScopedHeadless camera (true);
  MOPPE_CHECK (corners (Long) == corners (Tied));
}

MOPPE_TEST (figure_wet_fabric_darkens_without_repainting_the_next_rider) {
  auto k = game::pose_avatar (game::WalkerPose {}, 0.f * u::s);
  const auto jacket = [&] {
    render::DrawList dl;
    game::figure::draw (dl, k);
    // Clothes occupy the first draw run. Sample a jacket face
    // directly, skipping buttons and the folded placket.
    const auto triangles = game::figure::triangles ();
    const auto names = game::figure::colour_names ();
    for (auto i = 0u; i < game::hiker_model::clothes.triangle_count; ++i)
      if (std::string_view (names[triangles[i].colour]) == "jacket")
        return dl.vertices ().at (i * 3);
    return render::Vertex {};
  };
  const auto dry = jacket ();
  k.wetness = 1.f * blend_weight[one];
  const auto wet = jacket ();
  MOPPE_CHECK (wet.color.r < dry.color.r);
  MOPPE_CHECK (wet.surface.roughness < dry.surface.roughness);
  MOPPE_CHECK (wet.surface.coat > dry.surface.coat);
  k.wetness = {};
  const auto again = jacket ();
  MOPPE_CHECK (again.color.r == dry.color.r);
  MOPPE_CHECK (again.surface.roughness == dry.surface.roughness);
}

MOPPE_TEST (hiker_detail_tracks_the_skin_and_only_uploads_once_per_renderer) {
  using namespace game;
  using D = render::SurfaceDetail;
  if (!render::surface_detail_enabled ())
    return;
  struct Atlas : test::RecordingRenderer {
    std::shared_ptr<render::Texture> m_texture;
    std::vector<render::Vertex> m_vertices;
    render::TexturePtr create_texture (const render::TextureDesc& desc,
                                       const void* data) override {
      MOPPE_CHECK (!m_texture);
      MOPPE_CHECK (desc.width == 2048 && desc.height == 2048);
      MOPPE_CHECK (desc.format == render::TextureFormat::RGBA8);
      MOPPE_CHECK (desc.encoding == render::TextureEncoding::Linear);
      MOPPE_CHECK (desc.filter == render::TextureFilter::Mipmap);
      // Check both axes of the periodic border in the actual upload,
      // including the relief plane and the corners of all 8 swatches.
      const auto bytes = static_cast<const std::uint8_t*> (data);
      const auto pixel = [=] (int x, int y) {
        return bytes + 4 * (y * 2048 + x);
      };
      for (int j = 0; j < 2048; ++j)
        for (int tile = 0; tile < 2048; tile += 512)
          for (int i = tile; i < tile + 32; ++i) {
            MOPPE_CHECK (std::memcmp (pixel (i, j), pixel (i + 480, j), 4) ==
                         0);
            MOPPE_CHECK (std::memcmp (pixel (j, i), pixel (j, i + 480), 4) ==
                         0);
          }
      m_texture = std::make_shared<render::Texture> ();
      return m_texture;
    }
    bool draw_deformed (const render::DeformedMesh& mesh,
                        std::uint64_t) override {
      for (const auto& run : mesh.runs)
        MOPPE_CHECK (m_texture && run.texture == m_texture.get ());
      m_vertices.clear ();
      for (const auto& run : mesh.runs)
        for (auto i : mesh.indices.subspan (run.first, run.count))
          m_vertices.push_back (mesh.vertices[i]);
      return true;
    }
  } atlas;
  const auto draw = [&] (const AvatarSkeleton& k) {
    const figure::ScopedStream local (atlas, 0);
    render::DrawList scene;
    figure::draw (scene, k);
    MOPPE_CHECK (scene.empty ());
  };
  WalkerPose w;
  auto k = pose_avatar (w, 0.f * u::s);
  draw (k);
  const auto dry = atlas.m_vertices;
  MOPPE_CHECK (!dry.empty ());
  k.wetness = k.surface_water = 1.f * blend_weight[one];
  k.eyes_closed = 1.f * blend_weight[one];
  k.mouth_open = 1.f * blend_weight[one];
  draw (k);
  MOPPE_CHECK (dry.size () == atlas.m_vertices.size ());
  std::array<std::size_t, 24> samples {};
  for (std::size_t i = 0; i < dry.size (); ++i) {
    const auto& a = dry[i];
    const auto& b = atlas.m_vertices[i];
    MOPPE_CHECK (a.flutter == b.flutter && a.flutter < samples.size ());
    MOPPE_CHECK (a.u == b.u && a.v == b.v);
    MOPPE_CHECK (std::isfinite (a.u) && std::isfinite (a.v));
    const auto kind = static_cast<D> (a.flutter);
    if (kind == D::Solid)
      continue;
    ++samples[a.flutter];
    MOPPE_CHECK (a.lit == 2 && b.lit > 2);
    if (kind == D::Skin)
      MOPPE_CHECK (b.lit == 255);
    if (kind == D::Linen)
      MOPPE_CHECK (b.lit < 160);
  }
  for (auto kind :
       { D::Skin, D::Hair, D::Linen, D::Twill, D::Leather, D::Canvas })
    MOPPE_CHECK (samples[std::size_t (kind)] > 100);
}

MOPPE_TEST (shirt_only_shades_under_attached_or_tensioned_webbing) {
  using namespace game;
  auto k = pose_avatar (WalkerPose {}, 0.f * u::s);
  AvatarCustomization style;
  style.neckerchief = Neckerchief::None;
  const figure::ScopedAvatar wardrobe (&style);
  const auto shirt = [&] {
    render::DrawList dl;
    figure::draw (dl, k);
    std::vector<std::uint8_t> shade;
    const auto& part = hiker_model::clothes;
    for (auto i = 0u; i < part.triangle_count * 3; ++i)
      shade.push_back (dl.vertices ().at (i).wind);
    return shade;
  };
  k.wearing_pack = false;
  const auto bare = shirt ();
  k.wearing_pack = true;
  const auto worn = shirt ();
  k.strap_pull = .027f * u::m;
  const auto lifted = shirt ();
  const auto triangles = figure::triangles ();
  std::size_t contact = 0, release = 0, open = 0;
  for (std::size_t i = 0; i < bare.size (); ++i) {
    MOPPE_CHECK (bare[i] <= lifted[i] && lifted[i] <= worn[i]);
    const auto p = rest_point (triangles[i / 3].vertex[i % 3]);
    if (p[0] < 0.f || p[2] <= 0.f)
      MOPPE_CHECK (lifted[i] == worn[i]);
    if (p[2] > .06f && worn[i] > bare[i] + 30)
      ++contact;
    if (worn[i] > lifted[i] + 12)
      ++release;
    if (bare[i] == worn[i])
      ++open;
  }
  MOPPE_CHECK (contact > 100 && release > 20);
  MOPPE_CHECK (open > bare.size () / 4);
  k.wearing_pack = false;
  k.loose_pack.emplace ();
  MOPPE_CHECK (shirt () == bare);
}

MOPPE_TEST (figure_idle_keeps_submillimetre_motion_at_the_trailhead) {
  // At the edge of an 80 km world the entire breath is about one
  // float step. Compare the moving arms, pack and head in camera space,
  // including the shoulder strap adjustment, not just a single frame.
  game::WalkerPose w;
  w.heading = unit_direction (Vec3 (.6f, 0, .8f));
  render::DrawList close, distant;
  const auto capture = [&] (render::DrawList& dl, Vec3 at, seconds_t time) {
    w.position = position (at);
    dl.clear (position (at + Vec3 (0, 1, 3)));
    game::render_walker (dl, w, time);
  };
  meters_t worst {};
  for (int i = 0; i < 80; ++i) {
    const auto time = (.1f * i) * u::s;
    w.adjusting_pack = game::pack_adjustment (time);
    capture (close, Vec3 (), time);
    capture (distant, Vec3 (36726, 900, 35508), time);
    MOPPE_CHECK (!close.empty () &&
                 close.vertices ().size () == distant.vertices ().size ());
    for (std::size_t j = 0; j < close.vertices ().size (); j += 31) {
      const auto& a = close.vertices ()[j];
      const auto& b = distant.vertices ()[j];
      const auto gap = Vec3 (a.px - b.px, a.py - b.py, a.pz - b.pz);
      worst = std::max (worst, length (gap) * u::m);
    }
  }
  MOPPE_CHECK_NEAR (meters_value (worst), 0.f, .0001f);
}

MOPPE_TEST (figure_skin_never_tears_through_a_stride) {
  // Far from the origin, as in a real world, where any error in the blend
  // weights scales with the coordinates.
  game::WalkerPose walker;
  walker.position = position (Vec3 (700, 80, 650));
  walker.heading = unit_direction (Vec3 (0.6f, 0, 0.8f));
  std::vector<Vec3> points, normals;
  for (float speed : { 1.4f, 3.0f, 6.5f })
    for (int i = 0; i < 16; ++i) {
      walker.stride_speed = speed * u::m / u::s;
      walker.velocity = velocity (direction_value (walker.heading) * speed);
      walker.stride_phase = i / 16.0f * proportion[one];
      game::figure::skin (
        game::pose_avatar (walker, 0.0f * u::s), points, normals);
      const auto stretch = worst_stretch (points);
      // Creases stretch short edges (the boot at a running ankle about
      // twofold); a tear stretches them by tens.
      MOPPE_CHECK (stretch < 2.5f * scale_factor[one]);
    }
}

MOPPE_TEST (holding_pose_reaches_its_targets_with_true_limbs) {
  // A rider's targets, all within reach: the hands land exactly on them
  // and every limb keeps its length; the knees bend toward their poles.
  game::HoldPose hold;
  const Vec3 pelvis (300, 40, -200);
  hold.pelvis = position (pelvis);
  hold.lean = 0.5f * u::rad;
  const Vec3 forward = direction_value (hold.facing),
             up = direction_value (hold.up), right (1, 0, 0);
  for (int i = 0; i < 2; ++i) {
    const float side = i == 0 ? -1.0f : 1.0f;
    hold.wrist[i] =
      position (pelvis + forward * 0.45f + up * 0.35f + right * (side * 0.3f));
    hold.ankle[i] = position (pelvis - up * 0.6f + right * (side * 0.18f));
    hold.elbow_pole[i] = right * side;
    hold.knee_pole[i] = forward;
  }
  const game::AvatarSkeleton k = game::pose_holding (hold);
  namespace size = game::avatar_size;
  for (int i = 0; i < 2; ++i) {
    MOPPE_CHECK (apart (k.wrist[i], hold.wrist[i]) < 1e-4f);
    MOPPE_CHECK (apart (k.ankle[i], hold.ankle[i]) < 1e-4f);
    MOPPE_CHECK_NEAR (
      apart (k.elbow[i], k.shoulder[i]), meters_value (size::upper_arm), 1e-3f);
    MOPPE_CHECK_NEAR (
      apart (k.wrist[i], k.elbow[i]), meters_value (size::forearm), 1e-3f);
    MOPPE_CHECK_NEAR (
      apart (k.knee[i], k.hip[i]), meters_value (size::thigh), 1e-3f);
    MOPPE_CHECK_NEAR (
      apart (k.ankle[i], k.knee[i]), meters_value (size::shin), 1e-3f);
    const Vec3 middle =
      (position_value (k.hip[i]) + position_value (k.ankle[i])) * 0.5f;
    MOPPE_CHECK (dot (position_value (k.knee[i]) - middle, forward) > 0.0f);
  }

  // Skinned to that pose, far from the origin, nothing tears.
  std::vector<Vec3> points, normals;
  game::figure::skin (k, points, normals);
  MOPPE_CHECK (worst_stretch (points) < 2.5f * scale_factor[one]);
}

MOPPE_TEST (holding_pose_handles_coincident_targets_and_parallel_poles) {
  game::HoldPose h;
  for (int i = 0; i < 2; ++i) {
    h.wrist[i] = game::held_shoulder (h, i);
    h.ankle[i] = position (Vec3 (i ? .1f : -.1f, 0, 0));
    h.elbow_pole[i] = h.knee_pole[i] = Vec3 (0, -1, 0);
  }
  const auto k = game::pose_holding (h);
  namespace size = game::avatar_size;
  for (int i = 0; i < 2; ++i) {
    MOPPE_CHECK_NEAR (
      apart (k.elbow[i], k.shoulder[i]), meters_value (size::upper_arm), 1e-4f);
    MOPPE_CHECK_NEAR (
      apart (k.elbow[i], k.wrist[i]), meters_value (size::forearm), 1e-4f);
    MOPPE_CHECK_NEAR (
      apart (k.hip[i], k.knee[i]), meters_value (size::thigh), 1e-4f);
    MOPPE_CHECK_NEAR (
      apart (k.knee[i], k.ankle[i]), meters_value (size::shin), 1e-4f);
  }
}

namespace {
  // Point inside the curled fingers in the actual posed hand frame.
  Vec3 palm_centre (const game::AvatarSkeleton& k, int i) {
    const auto hand = game::figure::pose (k)[game::figure::hand + i];
    const Vec3 along (hand.y[0], hand.y[1], hand.y[2]);
    const Vec3 across (hand.z[0], hand.z[1], hand.z[2]);
    return position_value (k.wrist[i]) + along * .091f -
           across * (i ? .028f : -.028f);
  }
}

MOPPE_TEST (figure_fingers_retain_their_length_as_the_grip_closes) {
  // Sample the actual exported knuckles on both hands. A straight
  // interpolation of grip and rest shortens some fingers by a fifth.
  namespace model = game::hiker_model;
  auto k = game::pose_avatar (game::WalkerPose {}, {});
  for (int i = 0; i < 2; ++i)
    k.hand[i] = game::HandPose { unit_direction (Vec3 (0, -1, 0)),
                                 unit_direction (Vec3 (i ? 1 : -1, 0, 0)) };
  std::vector<Vec3> points, normals;
  std::array<meters_t, 8> lengths {};
  for (int step = 0; step <= 8; ++step) {
    k.relax[0] = k.relax[1] = (1.f - step * .125f) * blend_weight[one];
    game::figure::skin (k, points, normals);
    for (int finger = 0; finger < 8; ++finger) {
      const auto side = finger % 2;
      const auto start = model::fingers.first_vertex + 64 * finger;
      position_t previous {};
      meters_t extent {};
      for (int ring = 0; ring < 8; ++ring) {
        Vec3 sum {};
        for (int corner = 0; corner < 8; ++corner)
          sum += points[start + 8 * ring + corner];
        const auto centre = position (sum * .125f);
        if (ring > 0)
          extent += (centre - previous).magnitude ();
        previous = centre;
      }
      if (step == 0)
        lengths[finger] = extent;
      MOPPE_CHECK (extent > .93f * lengths[finger]);
      MOPPE_CHECK (extent < 1.07f * lengths[finger]);
      if (step == 8) {
        // The pad reaches the far side of the grip. A leaked sleeve
        // normal in the exporter once flattened the curl on both hands.
        const auto tip = x_of (previous) - x_of (k.wrist[side]);
        const auto depth = side ? -tip : tip;
        MOPPE_CHECK (depth > .050f * u::m && depth < .060f * u::m);
      }
    }
  }
}

MOPPE_TEST (the_loaded_strap_stays_between_the_thumb_and_fingers) {
  using namespace game;
  struct Grip : render::DeformedRenderer {
    std::vector<Vec3> at;
    bool draw_deformed (const render::DeformedMesh& mesh,
                        std::uint64_t) override {
      at.clear ();
      for (const auto& v : mesh.vertices)
        at.emplace_back (v.px, v.py, v.pz);
      return true;
    }
  } grip;
  const figure::ScopedStream local (grip, 0);
  AvatarCustomization style;
  const figure::ScopedAvatar wardrobe (&style);
  WalkerPose w;
  w.body.active = true;
  w.body.depth = .92f * blend_weight[one];
  constexpr auto web = hiker_model::harness;
  constexpr auto hand = hiker_model::fingers.first_vertex;
  const auto harness =
    figure::triangles ().subspan (web.first_triangle, web.triangle_count);
  for (auto build :
       { Physique::Trail, Physique::Lean, Physique::Broad, Physique::Stocky }) {
    style.physique = build;
    for (const auto air : { blend_weight_t {}, w.body.depth }) {
      w.body.breath = air;
      for (const auto load : { .745f * proportion[one],
                               .82f * proportion[one],
                               1.f * proportion[one] }) {
        w.adjusting_pack = load;
        const auto k = pose_avatar (w, 6.f * u::s);
        render::DrawList dl;
        figure::draw (dl, k);
        MOPPE_CHECK (grip.at.size () >=
                     hand + hiker_model::fingers.vertex_count);
        // Last three rings on each right digit. Use the actual skin
        // and leather triangles, including the build and breathing.
        for (auto end : { 128, 256, 384, 512, 774 }) {
          auto closest = 1.f * u::m;
          for (const auto& t : harness) {
            const auto& a = grip.at[t.vertex[0]];
            const auto& b = grip.at[t.vertex[1]];
            const auto& c = grip.at[t.vertex[2]];
            const auto n = cross (b - a, c - a);
            if (length2 (n) < 1e-18f)
              continue;
            const auto ab = cross (n, b - a), bc = cross (n, c - b),
                       ca = cross (n, a - c);
            for (int j = end - 24; j < end; ++j) {
              const auto& p = grip.at[hand + j];
              const auto edge = [&] (const auto& start,
                                     const auto& end) -> meters_t {
                const auto e = end - start;
                const auto q = p - start;
                return displacement (
                         q -
                         e * std::clamp (dot (q, e) / length2 (e), 0.f, 1.f))
                  .magnitude ();
              };
              const auto gap =
                dot (p - a, ab) < 0.f || dot (p - b, bc) < 0.f ||
                    dot (p - c, ca) < 0.f
                  ? std::min ({ edge (a, b), edge (b, c), edge (c, a) })
                  : std::abs (dot (p - a, n)) / length (n) * u::m;
              closest = std::min (closest, gap);
            }
          }
          MOPPE_CHECK (closest < .005f * u::m);
        }
      }
    }
  }
}

MOPPE_TEST (holding_pose_follows_the_bars_and_pedals_continuously) {
  namespace bike = game::mountain_bike_model;
  const Vec3 axis = normalized (bike::steering_top - bike::steering_head);
  game::HoldPose h;
  h.pelvis = position (bike::saddle + Vec3 (0, .07f, 0));
  game::AvatarSkeleton previous;
  for (int step = -180; step <= 180; ++step) {
    const radians_t fork = (step * .7f / 180.f) * u::rad;
    const Mat4 pivot =
      Mat4::translation (bike::steering_head) * Mat4::rotation (-fork, axis);
    const position_t grips[2] = {
      position (pivot.transform_point (bike::grip_left - bike::steering_head)),
      position (pivot.transform_point (bike::grip_right - bike::steering_head))
    };
    game::hold_handlebars (h, grips);
    const radians_t crank = (step * PI / 180.f) * u::rad;
    position_t pedals[2];
    for (int i = 0; i < 2; ++i) {
      const int side = i ? 1 : -1;
      h.knee_pole[i] = Vec3 (side * .12f, .2f, 1);
      h.elbow_pole[i] = Vec3 (side, -.4f, -.2f);
      const displacement_t offset =
        game::pedal_centre (displacement (bike::bottom_bracket),
                            displacement (bike::crank_end),
                            .055f * u::m,
                            crank,
                            side);
      pedals[i] = position (displacement_value (offset));
      game::foot_on_pedal (h, i, pedals[i], crank);
    }
    const auto k = game::pose_holding (h);
    for (int i = 0; i < 2; ++i) {
      MOPPE_CHECK (length (palm_centre (k, i) - position_value (grips[i])) <
                   1e-4f);
      // The actual sole must be on the top of the pedal cage.
      const Vec3 sole =
        normalized (position_value (k.toe[i]) - position_value (k.heel[i]));
      const Vec3 ball = position_value (k.heel[i]) + sole * .16f;
      MOPPE_CHECK_NEAR (
        length (ball - position_value (pedals[i])), .008f, 1e-4f);
      if (step > -180) {
        MOPPE_CHECK (apart (k.shoulder[i], previous.shoulder[i]) < .002f);
        MOPPE_CHECK (apart (k.elbow[i], previous.elbow[i]) < .003f);
      }
    }
    previous = k;
  }
}

MOPPE_TEST (holding_pose_keeps_hands_on_the_rim_at_full_lock) {
  game::HoldPose h;
  h.pelvis = position (Vec3 (20, 1, 12));
  const auto hub = position (Vec3 (20, 1.31f, 12.45f));
  const auto axis = unit_direction (normalized (Vec3 (0, -.55f, .84f)));
  for (int n = -24; n <= 24; ++n) {
    h.lean = 0.0f * u::rad;
    game::hold_steering_wheel (h, hub, axis, .21f * u::m, n * .1f * u::rad);
    const auto k = game::pose_holding (h);
    for (int i = 0; i < 2; ++i) {
      const auto radius = palm_centre (k, i) - position_value (hub);
      MOPPE_CHECK_NEAR (length (radius), .21f, 1e-4f);
      MOPPE_CHECK_NEAR (dot (radius, direction_value (axis)), 0.f, 1e-4f);
      MOPPE_CHECK (radius[0] * (i ? 1 : -1) > 0.1f);
    }
  }
}

MOPPE_TEST (avatar_reaches_for_a_canteen_and_brings_the_spout_to_the_lips) {
  using Mode = game::CanteenPose::Mode;
  game::WalkerPose w;
  for (const Mode mode : { Mode::filtering, Mode::drinking }) {
    w.canteen = game::CanteenPose { .mode = mode };
    auto previous = game::pose_avatar (w, 0.f * u::s);
    for (int step = 1; step <= 200; ++step) {
      w.canteen->progress = (step / 200.f) * proportion[one];
      const auto k = game::pose_avatar (w, 0.f * u::s);
      MOPPE_CHECK (k.canteen.has_value ());
      const auto& c = *k.canteen;
      const auto axis = direction_value (c.axis);
      const auto side = cross (axis, direction_value (c.front));
      for (int i = 0; i < 2; ++i) {
        MOPPE_CHECK (apart (k.wrist[i], previous.wrist[i]) < .06f);
        MOPPE_CHECK (apart (k.elbow[i], previous.elbow[i]) < .06f);
        MOPPE_CHECK_NEAR (apart (k.elbow[i], k.wrist[i]), .27f, 1e-4f);
        MOPPE_CHECK (length (palm_centre (k, i) -
                             position_value (game::hand_grip (k, i))) < .0001f);
      }
      if (step >= 80 && step <= 120) {
        const auto bottle = position_value (c.base);
        MOPPE_CHECK (length (palm_centre (k, 1) -
                             (bottle + axis * .085f + side * .051f)) < .0001f);
        if (mode == Mode::filtering) {
          MOPPE_CHECK (c.cartridge && c.flowing);
          const auto hand = palm_centre (k, 0);
          const auto grip = hand - (bottle + axis * .346f);
          MOPPE_CHECK_NEAR (dot (grip, axis), 0.f, .0001f);
          MOPPE_CHECK_NEAR (length (grip), .032f, .0001f);
          MOPPE_CHECK (k.hand[0].has_value ());
          MOPPE_CHECK_NEAR (
            dot (grip, direction_value (k.hand[0]->knuckles)), .032f, .0001f);
          const auto forearm = direction_of (k.wrist[0] - k.elbow[0]);
          MOPPE_CHECK (dot (direction_value (forearm),
                            direction_value (k.hand[0]->fingers)) > .90f);
        } else {
          const auto lips = position_value (k.neck) +
                            direction_value (k.head_up) * .098f +
                            direction_value (k.head_forward) * .145f;
          MOPPE_CHECK (length (bottle + axis * .195f - lips) < .0001f);
        }
      }
      previous = k;
    }
  }
}

MOPPE_TEST (figure_opposes_the_thumb_on_the_canteen_and_filter) {
  // The axis targets in the preceding test are also the centres
  // of the physical vessels, unlike the inside of a curled hand.
  namespace model = game::hiker_model;
  game::WalkerPose w;
  w.canteen = game::CanteenPose { .mode = game::CanteenPose::Mode::filtering,
                                  .progress = .5f * proportion[one] };
  const auto k = game::pose_avatar (w, {});
  const auto& c = *k.canteen;
  std::vector<Vec3> points, normals;
  game::figure::skin (k, points, normals);
  for (int digit = 0; digit < 10; ++digit) {
    const bool bottle = digit % 2;
    const auto& base = bottle ? c.base : *c.cartridge;
    const auto start = model::fingers.first_vertex +
                       (digit < 8 ? 64 * digit : 662 + 56 * (digit - 8));
    auto nearest = 1.f * u::m;
    for (int i = 0; i < (digit < 8 ? 64 : 56); ++i) {
      const auto delta = points[start + i] - position_value (base);
      const auto h = dot (delta, direction_value (c.axis));
      const bool band = h >= .050f && h <= .095f;
      const auto radius = (bottle ? (band ? .061f : .058f) : .044f) * u::m;
      const auto r = length (cross (delta, direction_value (c.axis))) * u::m;
      nearest = std::min (nearest, r - radius);
    }
    // A few millimetres of soft pad compression, with each finger
    // reaching the vessel and neither thumb passing through it.
    MOPPE_CHECK (nearest > -.004f * u::m && nearest < .003f * u::m);
  }
}

MOPPE_TEST (the_close_shadow_matches_the_clothed_silhouette) {
  using namespace game;
  struct Lens : test::RecordingRenderer, render::DeformedCaster {
    render::DrawList expected;
    position_t anchor = position (Vec3 (71426, 17, 69407));
    int skins = 0, proxies = 0;
    bool tracing = false;
    render::DeformedCaster* deformed_caster (position_t centre) override {
      MOPPE_CHECK ((centre - anchor).magnitude () < 2.f * u::m);
      return this;
    }
    bool silhouette (const render::ShadowSkin& skin) override {
      ++skins;
      const auto relative = skin.model.relative_to (position_value (anchor));
      std::size_t corner = 0;
      for (const auto& run : skin.runs) {
        MOPPE_CHECK (run.first + run.count <= skin.indices.size ());
        for (auto index : skin.indices.subspan (run.first, run.count)) {
          MOPPE_CHECK (index < skin.positions.size ());
          const auto& p = skin.positions[index];
          const auto& v = expected.vertices ().at (corner++);
          const auto at = relative.transform_point (Vec3 (p[0], p[1], p[2]));
          MOPPE_CHECK (length (at - Vec3 (v.px, v.py, v.pz)) < .00001f);
        }
      }
      MOPPE_CHECK (corner == expected.vertices ().size ());
      return tracing;
    }
    void ray_proxy (const render::Mesh&,
                    const render::MeshTransform& m) override {
      MOPPE_CHECK (tracing && m.origin == anchor);
      ++proxies;
    }
  } lens;
  AvatarCustomization style;
  const figure::ScopedAvatar wardrobe (&style);
  WalkerPose w;
  for (int i = 0; i < 3; ++i) {
    style.randomize (41 + i);
    style.eyewear = Eyewear::None;
    w.adjusting_pack = (i == 1 ? .94f : 0.f) * proportion[one];
    auto k = pose_avatar (w, 0.f * u::s);
    k.wearing_pack = i != 2;
    lens.expected.clear ();
    figure::draw (lens.expected, k);
    lens.tracing = i == 2;
    figure::cast_shadow (lens, k, lens.anchor);
    MOPPE_CHECK (lens.skins == i + 1);
    MOPPE_CHECK ((lens.proxies > 0) == lens.tracing);
  }
}

MOPPE_TEST (figure_stream_preserves_every_visible_corner) {
  using namespace game;
  struct Recorder : test::RecordingRenderer {
    render::DrawList reference;
    std::uint64_t last = 0;
    std::size_t upload_limit = 0;
    std::size_t first_person_size = 0;
    bool visible = true;
    bool in_scene (position_t, meters_t) const override {
      return visible;
    }
    bool draw_deformed (const render::DeformedMesh& mesh,
                        std::uint64_t id) override {
      MOPPE_CHECK (id && visible);
      last = id;
      MOPPE_CHECK (mesh.vertices.size () <= upload_limit);
      if (first_person_size)
        MOPPE_CHECK (mesh.vertices.size () == first_person_size);
      MOPPE_CHECK (mesh.runs.size () <= 6);
      const auto& expected = reference.vertices ();
      // Check even the compact eye layout against the original draw.
      MOPPE_CHECK (mesh.vertices.size () < expected.size ());
      MOPPE_CHECK (mesh.vertices.size () * 4 < mesh.indices.size ());
      std::size_t corner = 0;
      for (const auto& run : mesh.runs) {
        MOPPE_CHECK (run.count && run.state == reference.runs ()[0].state);
        MOPPE_CHECK (run.first + run.count <= mesh.indices.size ());
        for (const auto index : mesh.indices.subspan (run.first, run.count)) {
          MOPPE_CHECK (index < mesh.vertices.size ());
          const auto& v = mesh.vertices[index];
          MOPPE_CHECK (std::memcmp (&expected.at (corner++), &v, sizeof v) ==
                       0);
        }
      }
      MOPPE_CHECK (corner == expected.size ());
      return true;
    }
  } r;
  WalkerPose w;
  w.position = position (Vec3 (36000, 50, 35000));
  auto k = pose_avatar (w, 0.f * u::s);
  AvatarCustomization style;
  const figure::ScopedAvatar wardrobe (&style);
  render::DrawList out;
  std::uint64_t local_id = 0;
  for (int i = 0; i < 16; ++i) {
    style.randomize (13 + i);
    k.wearing_pack = (i & 1) != 0;
    k.full_face_helmet = (i & 2) != 0;
    k.skis = i % 4 == 2;
    k.skates = i % 4 == 1;
    r.upload_limit = k.skis     ? figure::vertices ().size ()
                     : k.skates ? hiker_model::skis.first_vertex
                                : hiker_model::skates.first_vertex;
    namespace model = hiker_model;
    const auto& shoes = k.skis     ? model::skis
                        : k.skates ? model::skates
                                   : model::boots;
    r.first_person_size =
      i % 3 == 0 ? model::arms.vertex_count + model::legs.vertex_count +
                     model::fingers.vertex_count + shoes.vertex_count
                 : 0;
    const figure::ScopedHeadless camera (i % 3 == 0);
    r.reference.clear (w.position);
    figure::draw (r.reference, k);
    out.clear (w.position);
    const figure::ScopedStream local (r, 0);
    figure::draw (out, k);
    MOPPE_CHECK (r.last && (!local_id || r.last == local_id));
    local_id = r.last;
    const figure::ScopedStream peer (r, 1);
    figure::draw (out, k);
    MOPPE_CHECK (r.last != local_id);
    r.visible = false;
    figure::draw (out, k);
    r.visible = true;
    MOPPE_CHECK (out.empty ());
  }
}

MOPPE_TEST (figure_neckerchief_tips_move_but_the_knot_stays_pinned) {
  using namespace game;
  auto k = pose_avatar (WalkerPose {}, 0.f * u::s);
  std::vector<Vec3> a, b, normals;
  figure::skin (k, a, normals);
  k.scarf_pitch = .6f * u::rad;
  k.scarf_sway = -.4f * u::rad;
  figure::skin (k, b, normals);
  const auto flex = [&] (const model_mesh::Mesh& part) {
    meters_t most {};
    for (auto v = part.first_vertex; v < part.first_vertex + part.vertex_count;
         ++v)
      most = std::max (most, length (b[v] - a[v]) * u::m);
    return most;
  };
  MOPPE_CHECK (flex (hiker_model::kerchief) == meters_t {});
  MOPPE_CHECK (flex (hiker_model::tails) > .05f * u::m);
}

namespace {
  // Check the skinned trousers against the outside of the wheel, across
  // all four builds. The knee joint itself can be well clear either way.
  meters_t knee_clearance (const render::DeformedMesh& mesh,
                           const displacement_t& hub,
                           const displacement_t& column,
                           const displacement_t& left,
                           const displacement_t& right) {
    const auto axis = direction_of (column - hub);
    const auto radius = length (displacement_value (left - right)) * .5f * u::m;
    const auto& legs = game::hiker_model::legs;
    meters_t closest = 10.f * u::m;
    // The cockpit compacts the visible parts. Triangle ranges stay
    // fixed, while the vertex offset can refer to an earlier draw.
    for (const auto i : mesh.indices.subspan (3 * legs.first_triangle,
                                              3 * legs.triangle_count)) {
      MOPPE_CHECK (i < mesh.vertices.size ());
      const auto& v = mesh.vertices[i];
      const auto p = displacement (Vec3 (v.px, v.py, v.pz)) - hub;
      const auto depth =
        dot (displacement_value (p), direction_value (axis)) * u::m;
      const auto to_axis =
        length (displacement_value (p - along (axis, depth))) * u::m;
      closest = std::min (closest, libm::hypot (depth, to_axis - radius));
    }
    return closest;
  }
}

MOPPE_TEST (figure_pickup_driver_clears_the_steering_wheel) {
  using namespace game;
  struct Driver : test::RecordingRenderer {
    meters_t m_clearance = 10.f * u::m;
    bool draw_deformed (const render::DeformedMesh& mesh,
                        std::uint64_t) override {
      namespace cab = pickup_model;
      m_clearance = knee_clearance (mesh,
                                    displacement (cab::steering_hub),
                                    displacement (cab::steering_column),
                                    displacement (cab::grip_left),
                                    displacement (cab::grip_right));
      return true;
    }
  } r;
  const figure::ScopedStream local (r, 0);
  const figure::ScopedHeadless camera (true);
  render::DrawList out;
  AvatarCustomization style;
  const figure::ScopedAvatar wardrobe (&style);
  for (const auto build :
       { Physique::Trail, Physique::Lean, Physique::Broad, Physique::Stocky }) {
    style.physique = build;
    r.m_clearance = 10.f * u::m;
    render_pickup (r, out, CarPose {}, { .driver = true }, 0);
    // The steering rim is 34 mm thick.
    MOPPE_CHECK (r.m_clearance < 1.f * u::m);
    MOPPE_CHECK (r.m_clearance > .020f * u::m);
  }
}

MOPPE_TEST (the_caddy_driver_can_see_under_the_header_and_clear_the_rim) {
  using namespace game;
  struct Driver : test::RecordingRenderer {
    meters_t m_knee = 10.f * u::m;
    meters_t m_cap {};
    meters_t m_eye {};
    bool draw_deformed (const render::DeformedMesh& mesh,
                        std::uint64_t) override {
      namespace cab = caddy_model;
      m_knee = knee_clearance (mesh,
                               displacement (cab::steering_hub),
                               displacement (cab::steering_column),
                               displacement (cab::grip_left),
                               displacement (cab::grip_right));
      const auto vertices = [&mesh] (const model_mesh::Mesh& part) {
        return mesh.vertices.subspan (part.first_vertex, part.vertex_count);
      };
      for (const auto& v : vertices (hiker_model::cap))
        m_cap = std::max (m_cap, v.py * u::m);
      for (const auto& v : vertices (hiker_model::eyes))
        m_eye = std::max (m_eye, v.py * u::m);
      return true;
    }
  } r;
  const figure::ScopedStream local (r, 0);
  render::DrawList out;
  AvatarCustomization style;
  style.hairstyle = HairStyle::Cap;
  const figure::ScopedAvatar wardrobe (&style);
  for (const auto build :
       { Physique::Trail, Physique::Lean, Physique::Broad, Physique::Stocky }) {
    style.physique = build;
    r.m_cap = r.m_eye = 0.f * u::m;
    render_caddy (r, out, CarPose {}, { .driver = true }, 0);
    // Coordinates from the axles, 288 mm off the road. The windscreen
    // ends at 1.37 m and the moulded headliner rises to 1.42 m.
    MOPPE_CHECK (r.m_knee > .020f * u::m && r.m_knee < 1.f * u::m);
    MOPPE_CHECK (r.m_eye > .84f * u::m && r.m_eye < 1.04f * u::m);
    MOPPE_CHECK (r.m_cap > r.m_eye && r.m_cap < 1.132f * u::m);
  }
}

MOPPE_TEST (the_caddy_speedometer_sweeps_the_dial_with_ground_speed) {
  using namespace game;
  struct Gauge : test::RecordingRenderer {
    direction_t m_tip {};
    position_t m_origin = position (Vec3 (72113, 30, 69015));
    void draw_mesh_at (const render::Mesh&,
                       const render::MeshTransform& model,
                       std::uint64_t) override {
      // The needle stays within a tenth of a millimetre of the spindle
      // even at the far end of an 80 km map.
      const auto transform = model.relative_to (position_value (m_origin));
      if (length (transform.transform_point (Vec3 ()) - caddy_model::spindle) <
          .0001f)
        m_tip = unit_direction (
          transform.transform_vector (Vec3 (.8660254f, -.5f, 0)));
    }
  } r;
  render::DrawList out;
  CarPose car;
  car.position = r.m_origin;
  out.clear (car.position);
  for (const auto kmh : { 0, 80, -80, 190 }) {
    // A bounce or sideways slide doesn't wind the needle around the dial.
    car.velocity = velocity (Vec3 (8, -5, kmh / 3.6f));
    r.m_tip = {};
    render_caddy (r, out, car, { .driver = true }, 0);
    if (kmh == 0)
      MOPPE_CHECK_NEAR (direction_value (r.m_tip)[0], .8660254f, .001f);
    else if (std::abs (kmh) == 80)
      MOPPE_CHECK_NEAR (direction_value (r.m_tip)[1], 1.f, .001f);
    else
      MOPPE_CHECK_NEAR (direction_value (r.m_tip)[0], -.8660254f, .001f);
  }
}

MOPPE_TEST (the_cab_instruments_read_map_heading_and_ground_speed) {
  using namespace game;
  struct Dials : test::RecordingRenderer {
    displacement_t m_needle {}, m_card {};
    direction_t m_mark {};
    bool m_heading {}, m_speed {};
    void draw_mesh_at (const render::Mesh&,
                       const render::MeshTransform& transform,
                       std::uint64_t) override {
      const auto& at = transform.local;
      const auto hub = displacement (at.transform_point (Vec3 ()));
      // The cardinal letter facing forward and the speed hand at
      // 80 km/h both stand upright, directly under the top index.
      if ((hub - m_card).magnitude () < .0001f * u::m)
        m_heading = at.transform_vector (direction_value (m_mark))[1] > .999f;
      if ((hub - m_needle).magnitude () < .0001f * u::m)
        m_speed = at.transform_vector (Vec3 (.8660254f, -.5f, 0))[1] > .999f;
    }
  } r;
  render::DrawList out;
  const FleetScene scene { .r = r, .dl = out };
  CarPose car;
  car.position = position (Vec3 (72113, 30, 69015));
  out.clear (car.position);
  for (const auto& forward :
       { Vec3 (0, 0, -1), Vec3 (1, 0, 0), Vec3 (0, 0, 1), Vec3 (-1, 0, 0) }) {
    car.forward = unit_direction (forward);
    car.velocity = velocity (forward * (80.f / 3.6f));
    const auto frame = model_mesh::body_frame ({}, car.forward, car.up);
    r.m_mark = unit_direction (Vec3 (-forward[0], -forward[2], 0));
    const auto check =
      [&] (auto draw, displacement_t needle, displacement_t card) {
        r.m_needle =
          displacement (frame.transform_point (displacement_value (needle)));
        r.m_card =
          displacement (frame.transform_point (displacement_value (card)));
        r.m_heading = r.m_speed = false;
        draw (scene, car, Riders { .driver = Outfit::blue_jacket }, 0);
        MOPPE_CHECK (r.m_heading);
        MOPPE_CHECK (r.m_speed);
      };
    check (render_police_car,
           displacement (police_car_model::spindle),
           displacement (police_car_model::card));
    check (render_rally_car,
           displacement (rally_car_model::spindle),
           displacement (rally_car_model::card));
  }
}

MOPPE_TEST (skate_steel_meets_the_ice_in_a_stride_turn_and_stop) {
  using namespace game;
  WalkerPose w;
  w.runners = { .kind = game::Walker::Runners::skates,
                .push = 1.f * proportion[one] };
  w.stride_speed = 10.f * u::m / u::s;
  std::vector<Vec3> points, normals;
  const auto& shoes = hiker_model::skates;
  const auto vertices = figure::vertices ();
  // Check Blender's actual skinned rocker and the IK ground contacts
  // together. A boot slipping a centimetre up the rig reads as hovering.
  for (int step = 0; step != 35; ++step) {
    w.runners.stop_left = step == 34;
    w.runners.brake = (step >= 33 ? 1.f : 0.f) * proportion[one];
    w.stride_phase = (step % 16) / 16.f * proportion[one];
    w.turn_speed = (step < 16 ? 0.f : 1.f) * u::rad / u::s;
    const auto k = pose_avatar (w, 0.f * u::s);
    figure::skin (k, points, normals);
    const auto blades = skate_blades (w);
    std::array<meters_t, 2> low { 1.f * u::m, 1.f * u::m };
    for (auto v = shoes.first_vertex;
         v < shoes.first_vertex + shoes.vertex_count;
         ++v) {
      const auto y = static_cast<float> (points[v][1]) * u::m;
      MOPPE_CHECK (y > -.003f * u::m);
      const auto i = vertices[v].bone[0] - figure::foot;
      if (i == 0 || i == 1)
        low[i] = std::min (low[i], y);
    }
    MOPPE_CHECK (std::min (low[0], low[1]) < .002f * u::m);
    for (int i = 0; i != 2; ++i)
      if (blades[i].down)
        MOPPE_CHECK (abs (low[i]) < .002f * u::m);
  }
}

MOPPE_TEST (both_ski_edges_and_the_pole_baskets_follow_the_support_plane) {
  using namespace game;
  WalkerPose w;
  w.runners.kind = Walker::Runners::skis;
  w.ground_normal = unit_direction (normalized (Vec3 (.18f, 1, .32f)));
  std::vector<Vec3> points, normals;
  const auto& skis = hiker_model::skis;
  const auto vertices = figure::vertices ();
  const auto up = direction_value (w.ground_normal);
  for (int frame = 0; frame < 36; ++frame) {
    w.stride_speed = (frame < 16 ? 3.f : 14.f) * u::m / u::s;
    w.runners.push = (frame < 16 ? 1.f : 0.f) * proportion[one];
    w.runners.tuck = (frame >= 16 && frame < 20 ? 1.f : 0.f) * proportion[one];
    w.runners.brake = (frame > 31 ? 1.f : 0.f) * proportion[one];
    w.stride_phase = (frame % 16) / 16.f * proportion[one];
    w.turn_speed = (frame < 20 ? 0.f : frame < 26 ? 1.f : -1.f) * u::rad / u::s;
    const auto k = pose_avatar (w, 0.f * u::s);
    MOPPE_CHECK (k.skis && !k.skates);
    figure::skin (k, points, normals);
    std::array<meters_t, 2> low { 1.f * u::m, 1.f * u::m };
    for (auto v = skis.first_vertex; v < skis.first_vertex + skis.vertex_count;
         ++v) {
      const auto i = vertices[v].bone[0] - figure::foot;
      // The gaiter and reflective band follow the lower leg.
      if (vertices[v].bone[0] == figure::shin ||
          vertices[v].bone[0] == figure::shin + 1)
        continue;
      MOPPE_CHECK (i == 0 || i == 1);
      const meters_t h = dot (points[v], up) * u::m;
      low[i] = std::min (low[i], h);
    }
    for (int i = 0; i != 2; ++i) {
      MOPPE_CHECK_NEAR (meters_value (low[i]), 0.f, .006f);
      MOPPE_CHECK (k.ski_pole[i].has_value ());
      const auto tip = hand_grip (k, i) + quantity_cast<isq::position_vector> (
                                            along (*k.ski_pole[i], pole_reach));
      MOPPE_CHECK (dot (position_value (tip), up) > -.003f);
    }
  }
}

MOPPE_TEST (the_helicopter_crew_and_instruments_follow_the_aircraft) {
  using namespace game;
  namespace m = helicopter_model;
  struct Cabin : test::RecordingRenderer {
    int m_count = 0;
    meters_t m_stick = 1.f * u::m;
    meters_t m_collective = 1.f * u::m;
    direction_t m_sky {};
    direction_t m_north {};
    bool draw_deformed (const render::DeformedMesh& mesh,
                        std::uint64_t) override {
      if (++m_count == 1) {
        const auto& fingers = hiker_model::fingers;
        for (const auto& v : mesh.vertices.subspan (fingers.first_vertex,
                                                    fingers.vertex_count)) {
          const auto p = displacement (Vec3 (v.px, v.py, v.pz));
          m_stick =
            std::min (m_stick, (p - displacement (m::stick_grip)).magnitude ());
          m_collective = std::min (
            m_collective, (p - displacement (m::collective_grip)).magnitude ());
        }
      }
      return true;
    }
    void draw_mesh (const render::Mesh&,
                    const Mat4& t,
                    std::uint64_t slot) override {
      if (slot == 5)
        m_sky = unit_direction (t.transform_vector (Vec3 (0, 1, 0)));
      if (slot == 6)
        m_north = unit_direction (
          t.transform_vector (normalized (m::panel_up - m::gyro)));
    }
  } r;
  const figure::ScopedStream local (r, 0);
  render::DrawList out;
  const FleetScene scene { .r = r, .dl = out };
  const Riders crew { .driver = Outfit::blue_jacket,
                      .passenger = Outfit::rust_jacket };
  render_helicopter (scene, {}, crew, 0);
  MOPPE_CHECK (r.m_count == 2);
  MOPPE_CHECK (r.m_stick < .042f * u::m);
  MOPPE_CHECK (r.m_collective < .042f * u::m);
  const direction_t high = direction_of (displacement (m::panel_up - m::gyro));
  MOPPE_CHECK_NEAR (
    dot (direction_value (high), direction_value (r.m_sky)), 1.f, .001f);
  MOPPE_CHECK_NEAR (
    dot (direction_value (high), direction_value (r.m_north)), -1.f, .001f);
  // Due east the north needle must lie across the panel, pointing left.
  HelicopterPose east;
  east.forward = unit_direction (Vec3 (1, 0, 0));
  render_helicopter (scene, east, {}, 0);
  MOPPE_CHECK_NEAR (direction_value (r.m_north)[2], -1.f, .001f);
  // Banking draws the globe's blue pole towards the raised side.
  HelicopterPose bank;
  bank.up = unit_direction (Vec3 (-.6f, .8f, 0.f));
  render_helicopter (scene, bank, {}, 0);
  const direction_t port = unit_direction (Vec3 (.8f, .6f, 0.f));
  MOPPE_CHECK_NEAR (
    dot (direction_value (port), direction_value (r.m_sky)), .6f, .001f);
}

MOPPE_TEST (motocross_steering_carries_both_hands_and_the_helmet_looks_ahead) {
  using namespace game;
  struct Rider : test::RecordingRenderer {
    position_t m_eye {};
    Mat4 m_helmet, m_bars;
    std::vector<displacement_t> m_fingers;
    void draw_mesh_at (const render::Mesh&,
                       const render::MeshTransform& transform,
                       std::uint64_t id) override {
      if (id == 0x40)
        m_helmet = transform.relative_to (position_value (m_eye));
      if (id == 7)
        m_bars = transform.relative_to (position_value (m_eye));
    }
    bool draw_deformed (const render::DeformedMesh& mesh,
                        std::uint64_t) override {
      const auto& fingers = hiker_model::fingers;
      m_fingers.clear ();
      for (const auto& v :
           mesh.vertices.subspan (fingers.first_vertex, fingers.vertex_count))
        m_fingers.push_back (displacement (Vec3 (v.px, v.py, v.pz)));
      return true;
    }
  } r;
  const figure::ScopedStream local (r, 0);
  render::DrawList out;
  VehiclePose bike;
  const auto ride = [&] (position_t at, seconds_t time) {
    bike.position = at;
    r.m_eye = position (position_value (at) + Vec3 (3, 1, 2));
    out.clear (r.m_eye);
    render_vehicle (r, out, bike, true, 0, Outfit::blue_jacket, false, time);
    for (auto grip : { bike_model::grip_left, bike_model::grip_right }) {
      const auto target = displacement (
        r.m_bars.transform_point (grip - bike_model::steering_head));
      meters_t nearest = 1.f * u::m;
      for (auto finger : r.m_fingers)
        nearest = std::min (nearest, (finger - target).magnitude ());
      MOPPE_CHECK (nearest < .04f * u::m);
    }
    return r.m_helmet.transform_point (Vec3 ());
  };
  const auto far = position (Vec3 (72050.f, 320.f, 66706.f));
  const auto rest = ride ({}, {});
  MOPPE_CHECK (length (ride (far, .8f * u::s) - rest) > .005f);
  bike.rider_tension = 1.f * proportion[one];
  MOPPE_CHECK (ride ({}, {})[1] < rest[1] - .04f);
  for (const auto sign : { -1, 1 }) {
    bike.fork = sign * .54f * u::rad;
    const auto near = ride ({}, {});
    // At 72 km, rounding the neck to a map position moves it up to
    // 4 mm relative to the rider. The same offset must survive a turn.
    MOPPE_CHECK (length (ride (far, {}) - near) < .0001f);
    MOPPE_CHECK (sign * r.m_helmet.at (2, 0) < -.3f);
    MOPPE_CHECK (sign * (near[0] - rest[0]) < -.06f);
    // The inside grip dips. The front axle stays on the fork axis.
    MOPPE_CHECK (sign * r.m_bars.at (0, 1) > .15f);
    const auto axle = bike_model::front_axle - bike_model::steering_head;
    MOPPE_CHECK (length (r.m_bars.transform_vector (axle) - axle) < .001f);
  }
  bike.fork = {};
  bike.rider_tension = {};
  bike.boost_level = 1.f * proportion[one];
  MOPPE_CHECK (length (ride (far, {}) - rest) < .0001f);
  bike.rider_lean = 1.f * control_signal[one];
  for (const auto angle : { 89.f, 90.f, 91.f }) {
    const radians_t pitch = angle * u::deg;
    bike.render_orientation =
      unit_direction (Vec3 (0, sin (pitch), cos (pitch)));
    bike.render_normal = unit_direction (Vec3 (0, cos (pitch), -sin (pitch)));
    ride (far, {});
    MOPPE_CHECK (r.m_helmet.at (2, 2) > .97f);
  }
}

MOPPE_TEST (the_jeep_holds_the_wheel_precisely_on_a_distant_road) {
  using namespace game;
  struct Driver : test::RecordingRenderer {
    std::vector<displacement_t> m_fingers;
    bool m_spare = false;
    void
    draw_mesh (const render::Mesh&, const Mat4& t, std::uint64_t) override {
      const auto p = displacement (t.transform_point (Vec3 ()));
      // In the turned car below, the spare's hub still lies aft and
      // its painted face (wheel -X) points straight back.
      const direction_t back = unit_direction (Vec3 (-.6f, 0.f, -.8f));
      const auto hub = displacement (jeep_model::wheel_spare);
      const auto spare = along (back, -z_of (hub)) +
                         displacement (0.f * u::m, y_of (hub), 0.f * u::m);
      if ((p - spare).magnitude () < .0001f * u::m)
        m_spare = dot (t.transform_vector (Vec3 (-1, 0, 0)),
                       direction_value (back)) > .999f;
    }
    bool draw_deformed (const render::DeformedMesh& mesh,
                        std::uint64_t) override {
      const auto& fingers = hiker_model::fingers;
      for (const auto& v :
           mesh.vertices.subspan (fingers.first_vertex, fingers.vertex_count))
        m_fingers.push_back (displacement (Vec3 (v.px, v.py, v.pz)));
      return true;
    }
  } r;
  const figure::ScopedStream local (r, 0);
  const auto hands = [&] (position_t at) {
    render::DrawList out;
    out.clear (at);
    CarPose car;
    car.position = at;
    car.forward = unit_direction (Vec3 (0.6f, 0.f, 0.8f));
    car.steer = 0.19f * u::rad;
    r.m_fingers.clear ();
    render_jeep (r, out, car, { .driver = true }, 0);
    return r.m_fingers;
  };
  const auto near = hands ({});
  MOPPE_CHECK (r.m_spare);
  const auto far = hands (position (Vec3 (72050, 320, 66706)));
  MOPPE_CHECK (!near.empty () && near.size () == far.size ());
  for (size_t i = 0; i < near.size (); ++i)
    MOPPE_CHECK ((near[i] - far[i]).magnitude () < .0001f * u::m);
}

MOPPE_TEST (pointing_extends_the_chosen_arm_and_index_finger) {
  using namespace game;
  std::vector<Vec3> points, normals;
  const auto max_z_for_digit = [&] (int digit) {
    const auto base = hiker_model::fingers.first_vertex + digit * 64;
    meters_t best = -1e9f * u::m;
    for (int i = 0; i < 64; ++i)
      best = std::max (best, static_cast<float> (points[base + i][2]) * u::m);
    return best;
  };

  for (int side = 0; side < 2; ++side) {
    WalkerPose w;
    w.point_hand[side] = 1.f * proportion[one];
    const auto k = pose_avatar (w, 0.f * u::s);
    const int other = 1 - side;
    MOPPE_CHECK_NEAR (k.point[side].numerical_value_in (one), 1.f, 1e-5f);
    MOPPE_CHECK_NEAR (k.point[other].numerical_value_in (one), 0.f, 1e-5f);
    // Pointing arm stretches forward; the idle arm hangs beside the thigh.
    const auto reach = k.wrist[side] - k.shoulder[side];
    const auto idle = k.wrist[other] - k.shoulder[other];
    MOPPE_CHECK (z_of (reach) > .45f * u::m);
    MOPPE_CHECK (y_of (idle) < -.35f * u::m);
    MOPPE_CHECK (k.hand[side].has_value ());
    MOPPE_CHECK (direction_value (k.hand[side]->fingers)[2] > .95f);

    figure::skin (k, points, normals);
    // Index finger (digits 0/1) reaches well ahead of curled middle (2/3)
    // and pinky (6/7) on the pointing hand.
    const meters_t index_tip = max_z_for_digit (side);
    const meters_t middle_tip = max_z_for_digit (2 + side);
    const meters_t pinky_tip = max_z_for_digit (6 + side);
    MOPPE_CHECK (index_tip - middle_tip > .040f * u::m);
    MOPPE_CHECK (index_tip - pinky_tip > .045f * u::m);
  }

  // Both hands can point together and follow gaze pitch upward.
  WalkerPose both;
  both.point_hand = { 1.f * proportion[one], 1.f * proportion[one] };
  both.look_pitch = .6f * inclination[u::rad];
  const auto up_pose = pose_avatar (both, 0.f * u::s);
  for (int side = 0; side < 2; ++side) {
    const auto reach = up_pose.wrist[side] - up_pose.shoulder[side];
    MOPPE_CHECK (y_of (reach) > .20f * u::m);
    MOPPE_CHECK (z_of (reach) > .35f * u::m);
  }
}
