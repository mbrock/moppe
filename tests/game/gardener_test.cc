#include <moppe/game/boarding.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/sauna_seat.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/figure_rig.hh>
#include <moppe/shared/gardener.hh>
#include <moppe/shared/gardener_model.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace moppe::test::gardener_checks {
  using namespace game;
  namespace model = gardener_model;

  MOPPE_TEST (gardener_bind_weights_and_parts_are_self_contained) {
    const auto vertices = gardener::vertices ();
    const auto triangles = gardener::triangles ();
    MOPPE_CHECK (vertices.size () == model::body.vertex_count);
    MOPPE_CHECK (triangles.size () == model::body.triangle_count);
    for (const auto& v : vertices) {
      auto total = 0.f;
      for (int j = 0; j < 4; ++j) {
        MOPPE_CHECK (v.bone[j] < figure::bone_count);
        MOPPE_CHECK (v.weight[j] >= 0.f);
        // The weight columns may use distinct fixed-point grids.
        if (j > 0)
          MOPPE_CHECK (v.weight[j] <= v.weight[j - 1] + 1.f / 65535.f);
        total += v.weight[j];
      }
      MOPPE_CHECK_NEAR (total, 1.f, .0001f);
    }
    for (const auto* part : gardener::pieces ({}, false)) {
      MOPPE_CHECK (part && part->vertex_count && part->triangle_count);
      for (const auto& tri :
           triangles.subspan (part->first_triangle, part->triangle_count)) {
        MOPPE_CHECK (tri.colour < model::palette_names.size ());
        for (auto v : tri.vertex)
          MOPPE_CHECK (v >= part->first_vertex &&
                       v < part->first_vertex + part->vertex_count);
      }
    }
  }

  MOPPE_TEST (gardener_bare_feet_meet_the_ground_and_joints_survive_motion) {
    std::vector<position_t> points;
    std::vector<direction_t> normals;
    const auto check = [&] (const AvatarSkeleton& k) {
      gardener::skin (k, points, normals);
      for (std::size_t i = 0; i < points.size (); ++i) {
        MOPPE_CHECK ((points[i] - k.pelvis).magnitude () < 1.5f * u::m);
        MOPPE_CHECK_NEAR (length2 (direction_value (normals[i])), 1.f, .0001f);
      }
    };
    WalkerPose walker;
    check (pose_avatar (walker, {}));
    for (bool right : { false, true }) {
      auto sole = 1.f * u::m;
      for (auto i = model::feet.first_vertex; i < model::arms.first_vertex; ++i)
        if ((gardener::vertices ()[i].position[0] > 0) == right)
          sole = std::min (sole, y_of (points[i]));
      MOPPE_CHECK_NEAR (meters_value (sole), 0.f, .01f);
    }

    walker.stride_speed = 6.5f * u::m / u::s;
    walker.velocity = velocity (direction_value (walker.heading) * 6.5f);
    for (int i = 0; i < 12; ++i) {
      walker.stride_phase = (i / 12.f) * proportion[one];
      auto k = pose_avatar (walker, {});
      k.hem_sway = displacement (.019f * u::m, -.020f * u::m, -.018f * u::m);
      check (k);
    }
    const PlaceRest seat { .kind = PlaceRest::Kind::bench };
    check (pose_place_rest (seat, {}, {}, {}));
    check (mountain_bike_rider ({}));
    check (motocross_rider ({}, {}));
    check (caddy_driver ({}));
  }

  MOPPE_TEST (knivsta_walkers_stand_at_their_own_height_in_both_outfits) {
    for (const auto person :
         { Portrait::Cecilia, Portrait::Marcel, Portrait::MBrock }) {
      AvatarCustomization style { .kind = AvatarKind::Gardener,
                                  .portrait = person };
      const figure::ScopedAvatar wardrobe (&style);
      std::size_t dressed = 0;
      for (bool casual : { false, true }) {
        style.day_off = casual;
        render::DrawList dl;
        dl.scale (style.scale ());
        figure::draw (dl, pose_avatar (WalkerPose {}, {}));
        const auto [sole, crown] =
          std::ranges::minmax_element (dl.vertices (), {}, &render::Vertex::py);
        MOPPE_CHECK (sole != dl.vertices ().end ());
        MOPPE_CHECK_NEAR (sole->py, 0.f, .012f);
        const auto height = person == Portrait::Marcel    ? 2.f
                            : person == Portrait::Cecilia ? 1.75f
                                                          : 1.82f;
        MOPPE_CHECK_NEAR (crown->py, height, .015f);
        if (casual)
          MOPPE_CHECK (dl.vertices ().size () < dressed);
        else
          dressed = dl.vertices ().size ();
      }
    }
  }

  MOPPE_TEST (gardener_sleeves_keep_their_shape_at_the_handlebars) {
    const auto& mesh = gardener::mesh ();
    for (const auto& k :
         { mountain_bike_rider ({}), motocross_rider ({}, {}) }) {
      const auto moves =
        figure::rig::motions (figure::pose (k), model::rest_frames, k.pelvis);
      const auto posed = gardener::deform (k, { &model::arms });
      int cuffs[2] {};
      for (auto i = model::arms.first_vertex; i < model::grip.first_vertex;
           ++i) {
        const auto p = figure::rig::vec (mesh.vertices[i].position);
        if (p[1] < 1.265f || p[1] > 1.39f ||
            model::surfaces[mesh.paint_ids[i]] != render::SurfaceDetail::Linen)
          continue;
        const int arm = p[0] > 0;
        const auto rigid =
          displacement (moves[figure::upper_arm + arm].apply (p));
        MOPPE_CHECK ((posed[i].point - rigid).magnitude () < .001f * u::m);
        ++cuffs[arm];
      }
      MOPPE_CHECK (cuffs[0] && cuffs[1]);
    }
  }

  MOPPE_TEST (gardener_dress_spans_the_lap_through_a_saddle_transfer) {
    const auto rest = gardener::vertices ();
    const auto edges = gardener::triangles ().subspan (
      model::dress.first_triangle, model::dress.triangle_count);
    const auto pattern = [&] (std::size_t i) {
      const auto& p = rest[i].position;
      return position (Vec3 (p[0], p[1], p[2]));
    };
    for (int side : { -1, 1 }) {
      WalkerPose walker;
      walker.position = position (Vec3 (.52f * side, -.29f, -.15f));
      walker.heading = unit_direction (Vec3 (0, 0, -1));
      const auto start = pose_avatar (walker, {});
      const auto saddle = motocross_rider ({}, {});
      for (int step = 0; step <= 20; ++step) {
        const auto stage = step * .05f * proportion[one];
        const auto k = pose_boarding (start, saddle, side, stage, false);
        const auto worn = gardener::deform (k, { &model::dress });
        // The middle spans two legs. The old blended rotation could
        // reverse at the seam, stretching a single stitch half a metre.
        for (const auto& tri : edges)
          for (int e = 0; e < 3; ++e) {
            const auto a = tri.vertex[e], b = tri.vertex[(e + 1) % 3];
            const auto before = (pattern (a) - pattern (b)).magnitude ();
            const auto after = (worn[a].point - worn[b].point).magnitude ();
            MOPPE_CHECK (after - before < .105f * u::m);
          }
      }
    }
  }

  MOPPE_TEST (gardener_keys_separate_each_grip_and_mouth_from_the_face) {
    auto k = pose_avatar (WalkerPose {}, {});
    k.relax[0] = k.relax[1] = 1.f * blend_weight[one];
    std::vector<position_t> before, after;
    std::vector<direction_t> normals;
    gardener::skin (k, before, normals);
    k.relax[0] = {};
    k.mouth_open = 1.f * blend_weight[one];
    gardener::skin (k, after, normals);
    meters_t grip {}, lips {};
    for (std::size_t i = 0; i < before.size (); ++i) {
      const auto shift = (after[i] - before[i]).magnitude ();
      if (i >= model::grip.first_vertex && i < model::dress.first_vertex &&
          gardener::vertices ()[i].position[0] < 0.f)
        grip = std::max (grip, shift);
      else if (i >= model::smile.first_vertex && i < model::eyes.first_vertex)
        lips = std::max (lips, shift);
      else
        MOPPE_CHECK (shift == meters_t {});
    }
    MOPPE_CHECK (grip > .01f * u::m);
    MOPPE_CHECK (lips > .001f * u::m);
  }

  MOPPE_TEST (gardener_stream_switches_rigs_and_keeps_gear_but_no_pack) {
    struct Lens : render::DeformedRenderer {
      render::DrawList reference;
      std::uint32_t variant {};
      std::uint64_t id {};
      std::size_t size {}, corners {};
      bool draw_deformed (const render::DeformedMesh& mesh,
                          std::uint64_t identity) override {
        if (!corners) {
          size = mesh.vertices.size ();
          id = identity;
          variant = mesh.variant;
        } else {
          MOPPE_CHECK (identity != id);
        }
        for (const auto& run : mesh.runs)
          for (auto i : mesh.indices.subspan (run.first, run.count)) {
            MOPPE_CHECK (i < mesh.vertices.size ());
            const auto& v = reference.vertices ().at (corners++);
            MOPPE_CHECK (std::memcmp (&v, &mesh.vertices[i], sizeof v) == 0);
          }
        return true;
      }
    } lens;
    AvatarCustomization style;
    const figure::ScopedAvatar wardrobe (&style);
    WalkerPose w;
    w.position = position (Vec3 (71440.f, 230.f, 66800.f));
    auto k = pose_avatar (w, {});
    const auto record = [&] (bool first_person) {
      const figure::ScopedHeadless camera (first_person);
      lens.corners = 0;
      lens.reference.clear (w.position);
      figure::draw (lens.reference, k);
      render::DrawList out;
      out.clear (w.position);
      const figure::ScopedStream local (lens, 0);
      figure::draw (out, k);
      MOPPE_CHECK (out.empty ());
      MOPPE_CHECK (lens.corners == lens.reference.vertices ().size ());
      return lens.corners / 3;
    };
    record (false);
    const auto hiker = lens.variant;
    const auto id = lens.id;
    style.kind = AvatarKind::Gardener;
    style.cloak = Cloak::Rust;
    k.loose_pack.emplace ();
    MOPPE_CHECK (record (false) == model::body.triangle_count);
    MOPPE_CHECK (lens.id == id && lens.variant != hiker);
    MOPPE_CHECK (record (true) == model::collar.first_triangle);
    MOPPE_CHECK (lens.size == model::collar.first_vertex);
    k.full_face_helmet = true;
    MOPPE_CHECK (record (false) == model::smile.first_triangle);
    k.full_face_helmet = false;
    for (bool skate : { true, false }) {
      k.skates = skate;
      k.skis = !skate;
      const auto& gear = skate ? hiker_model::skates : hiker_model::skis;
      MOPPE_CHECK (record (false) == model::body.triangle_count -
                                       model::feet.triangle_count +
                                       gear.triangle_count);
      MOPPE_CHECK (record (true) == model::collar.first_triangle -
                                      model::feet.triangle_count +
                                      gear.triangle_count);
    }
  }

  MOPPE_TEST (gardener_casts_exactly_the_posed_dress_and_brim) {
    struct Lens : RecordingRenderer, render::DeformedCaster {
      render::DrawList reference;
      position_t origin = position (Vec3 (70200.f, 310.f, 65300.f));
      std::size_t corners {};
      render::DeformedCaster* deformed_caster (position_t) override {
        return this;
      }
      void ray_proxy (const render::Mesh&,
                      const render::MeshTransform&) override {}
      bool silhouette (const render::ShadowSkin& skin) override {
        const auto relative = skin.model.relative_to (position_value (origin));
        for (const auto& run : skin.runs)
          for (auto index : skin.indices.subspan (run.first, run.count)) {
            MOPPE_CHECK (index < skin.positions.size ());
            const auto& p = skin.positions[index];
            const auto at = relative.transform_point (Vec3 (p[0], p[1], p[2]));
            const auto& v = reference.vertices ().at (corners++);
            MOPPE_CHECK (length (at - Vec3 (v.px, v.py, v.pz)) < .00001f);
          }
        return false;
      }
    } lens;
    AvatarCustomization style;
    style.kind = AvatarKind::Gardener;
    const figure::ScopedAvatar wardrobe (&style);
    const PlaceRest seat { .kind = PlaceRest::Kind::bench };
    for (const auto& k : { pose_place_rest (seat, {}, {}, {}),
                           mountain_bike_rider ({}),
                           motocross_rider ({}, {}) }) {
      lens.corners = 0;
      lens.reference.clear ();
      figure::draw (lens.reference, k);
      figure::cast_shadow (lens, k, lens.origin);
      MOPPE_CHECK (lens.corners == lens.reference.vertices ().size ());
    }
  }

  MOPPE_TEST (gardener_rest_and_sauna_leave_the_peg_for_the_hiker) {
    AvatarCustomization style;
    style.kind = AvatarKind::Gardener;
    const figure::ScopedAvatar wardrobe (&style);
    WalkerPose walker;
    walker.position = position (Vec3 (0.f, 0.f, .82f));
    walker.heading = unit_direction (Vec3 (0, 0, -1));
    const auto up = unit_direction (Vec3 (0, 1, 0));
    const HammockSite hammock { .strap = { position (Vec3 (-2, 1.3f, 0)),
                                           position (Vec3 (2, 1.3f, 0)) },
                                .girth = { .14f * u::m, .14f * u::m } };
    SaunaPerformance sauna { .feet = SaunaPack::stance (0),
                             .lake = walker.heading };
    MOPPE_CHECK (sauna.pack.hang (0));
    sauna.pack.advance (SaunaPack::duration);
    auto seat = PlaceRest { .kind = PlaceRest::Kind::bench };
    for (const auto load : { .44f * proportion[one], 1.f * proportion[one] }) {
      const auto nap = pose_settling (hammock, {}, up, {}, walker, load);
      const auto sit = pose_sitting (seat, {}, {}, {}, walker, load);
      auto chair = seat;
      chair.transfer = PlaceRest::Transfer::left_chair;
      const auto porch =
        pose_place_visit (chair, walker, load, {}, {}, {}, nullptr);
      for (const auto& k : { nap, sit, porch })
        MOPPE_CHECK (!k.wearing_pack && !k.loose_pack);
    }
    MOPPE_CHECK (!sauna_hook ({}, &sauna));
    {
      const figure::ScopedAvatar hiker (nullptr);
      MOPPE_CHECK (sauna_hook ({}, &sauna).has_value ());
      MOPPE_CHECK (pose_place_rest (seat, {}, {}, {}).loose_pack.has_value ());
    }
    MOPPE_CHECK (!sauna_hook ({}, &sauna));
    MOPPE_CHECK (!pose_place_rest (seat, {}, {}, {}).loose_pack);
  }

  MOPPE_TEST (gardener_boards_a_caddy_without_taking_off_a_backpack) {
    FrameActors actors;
    actors.active_mode = Doing::on_foot ();
    actors.walker.emplace ();
    actors.walker->position = position (Vec3 (1.31f, -.29f, -.15f));
    actors.walker->heading = unit_direction (Vec3 (0, 0, -1));
    actors.walker->adjusting_pack = 1.f * proportion[one];
    BoardingMotion take;
    take.update (actors, play_time (0), nullptr, false, false);
    actors.active_mode = Doing::driving (Machine::caddy);
    actors.walker.reset ();
    for (int i = 1; i <= 100; ++i) {
      take.update (actors, play_time (.01 * i), nullptr, false, false);
      MOPPE_CHECK (take.figure.has_value ());
      const auto& k = take.figure->local;
      MOPPE_CHECK (!k.wearing_pack && !k.loose_pack);
      MOPPE_CHECK (k.strap_hold == blend_weight_t {});
    }
    MOPPE_CHECK (actors.fleet.caddy.door > 1.f * u::rad);
  }
}
