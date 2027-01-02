#include <moppe/mov/character.hh>
#include <moppe/mov/trunk_field.hh>

#include <tests/test.hh>

#include <limits>

using namespace moppe;

namespace {
  mov::Trunk upright (float x, float z, meters_t radius) {
    return { position (Vec3 (x, 0.0f, z)),
             unit_direction (Vec3 (0.0f, 1.0f, 0.0f)),
             12.0f * u::m,
             radius };
  }

  // A capsule of radius 0.45 m standing from 1 m to 2 m at (x, z).
  mov::TrunkContact probe (const mov::TrunkField& field, float x, float z) {
    return field.collide (
      position (Vec3 (x, 1.0f, z)), position (Vec3 (x, 2.0f, z)), 0.45f * u::m);
  }
}

MOPPE_TEST (streamed_cliff_stops_walkers_and_sweeps_only_inside_the_face) {
  mov::TrunkField field;
  field.set_trunks ({}, plan_extent (1000.f * u::m, 600.f * u::m));
  const auto start = position ({ 0, 0, -2 });
  field.focus (start);
  // A triangular wall facing -Z, straddling both seams. The top right
  // corner of its bounding box is open all the way down to boot height.
  const displacement_t points[] = { displacement ({ 0, 0, 0 }),
                                    displacement ({ 10, 0, 0 }),
                                    displacement ({ 0, 6, 0 }) };
  const std::uint32_t indices[] = { 0, 2, 1 };
  field.set_tile_rock (5, position ({ 998, 0, 601 }), points, indices);
  const auto walk = [&] (position_t feet) {
    const mov::WalkingGround flat {
      [] (plan_position_t) { return meters_t {}; },
      [] (plan_position_t) { return mov::GroundContact {}; }
    };
    mov::Character walker;
    walker.spawn (feet);
    for (int i = 0; i < 120; ++i)
      walker.step (1.f * u::s / 60, { velocity ({ 0, 0, 3 }) }, flat, &field);
    return z_of (walker.position ());
  };
  MOPPE_CHECK_NEAR (meters_value (walk (start)), .7f, .03f);
  MOPPE_CHECK (walk (position ({ 7.8f, 0, -2 })) > 2.f * u::m);
  MOPPE_CHECK (probe (field, 0, .8f).hit);
  const displacement_t hull[] = { displacement ({ 0, 1, 0 }),
                                  displacement ({ 0, 2, 0 }) };
  const auto sweep = [&] (position_t from) {
    return field.cast_solid (from, hull, .2f * u::m, displacement ({ 0, 0, 6 }))
      .numerical_value_in (one);
  };
  MOPPE_CHECK_NEAR (sweep (start), 2.8f / 6, .003f);
  MOPPE_CHECK (sweep (position ({ 7.8f, 0, -2 })) == 1.f);
  field.set_tile_rock (5, position ({ 998, 0, 603 }), points, indices);
  MOPPE_CHECK_NEAR (sweep (start), 4.8f / 6, .003f);
  const auto far = position ({ 1000, 0, 598 });
  field.focus (far);
  MOPPE_CHECK (sweep (start) == 1.f);
  MOPPE_CHECK_NEAR (sweep (far), 4.8f / 6, .003f);
  field.set_tile_rock (5, {}, {}, {});
  MOPPE_CHECK (sweep (far) == 1.f);
}

MOPPE_TEST (cliff_ledge_streams_by_face_bounds_not_tile_origin) {
  mov::TrunkField field;
  const auto feet = position ({ 2, 8, 3 });
  const displacement_t points[] = { displacement ({ 256, 1, 0 }),
                                    displacement ({ 256, 1, 10 }),
                                    displacement ({ 266, 1, 0 }) };
  const std::uint32_t indices[] = { 0, 1, 2 };
  field.set_tile_rock (0, position ({ -256, 4, 0 }), points, indices);
  field.focus (feet);
  const auto hit = field.cast_down (feet, .2f * u::m, 4.f * u::m);
  MOPPE_CHECK (hit.hit);
  MOPPE_CHECK_NEAR (meters_value (y_of (hit.point)), 5.f, .01f);
  const auto revision = field.revision ();
  field.set_tile_rock (0, position ({ 0, 4, 0 }), points, indices);
  MOPPE_CHECK (field.changed_since (revision, plan (feet), 1.f * u::m));
  MOPPE_CHECK (!field.cast_down (feet, .2f * u::m, 4.f * u::m).hit);
}

MOPPE_TEST (trunk_field_pushes_a_capsule_out_of_a_trunk) {
  mov::TrunkField field;
  std::vector<mov::Trunk> trunks { upright (0.0f, 0.0f, 0.3f * u::m) };
  field.set_trunks (std::move (trunks), plan_extent (0.0f * u::m, 0.0f * u::m));
  field.focus (position (Vec3 (0.0f, 0.0f, 0.0f)));
  MOPPE_CHECK (field.resident_cells () > 0);

  // Centres 0.5 m apart with radii 0.3 + 0.45: 0.25 m of overlap along +x.
  const mov::TrunkContact contact = probe (field, 0.5f, 0.0f);
  MOPPE_CHECK (contact.hit);
  MOPPE_CHECK_NEAR (direction_value (contact.normal)[0], 1.0f, 1e-3f);
  MOPPE_CHECK_NEAR (displacement_value (contact.push)[0], 0.25f, 0.02f);
  MOPPE_CHECK_NEAR (displacement_value (contact.push)[2], 0.0f, 1e-3f);

  const mov::TrunkContact clear = probe (field, 2.0f, 0.0f);
  MOPPE_CHECK (!clear.hit);
}

MOPPE_TEST (trunk_field_wraps_trunks_toward_the_focus) {
  mov::TrunkField field;
  std::vector<mov::Trunk> trunks { upright (10.0f, 10.0f, 0.3f * u::m) };
  field.set_trunks (std::move (trunks),
                    plan_extent (1000.0f * u::m, 1000.0f * u::m));
  // The same trunk, one period over: present only where the focus is.
  field.focus (position (Vec3 (1008.0f, 0.0f, 1010.0f)));
  const mov::TrunkContact wrapped = probe (field, 1010.5f, 1010.0f);
  MOPPE_CHECK (wrapped.hit);
  MOPPE_CHECK_NEAR (direction_value (wrapped.normal)[0], 1.0f, 1e-3f);
  const mov::TrunkContact canonical = probe (field, 10.5f, 10.0f);
  MOPPE_CHECK (!canonical.hit);
}

MOPPE_TEST (a_thin_wall_keeps_its_faces_across_the_world_seam) {
  const auto cast = [] (meters_t wall_z, meters_t eye_z) {
    mov::TrunkField field;
    field.set_trunks ({}, plan_extent (80000.f * u::m, 80000.f * u::m));
    mov::SolidBox wall;
    wall.center = at_height (plan_position (10.f * u::m, wall_z), 1.f * u::m);
    wall.half_extents = spatial_extent_in_metres (Vec3 (2, 1, .05f));
    field.append_boxes (std::span (&wall, 1));
    const auto eye = at_height (plan_position (10.f * u::m, eye_z), 1.f * u::m);
    field.focus (eye);
    return field
      .cast_mover (eye, {}, {}, .3f * u::m, displacement (Vec3 (0, 0, 2)))
      .numerical_value_in (one);
  };
  const auto near = cast (15.f * u::m, 14.f * u::m);
  MOPPE_CHECK_NEAR (near, .325f, .005f);
  MOPPE_CHECK_NEAR (cast (79999.f * u::m, 79998.f * u::m), near, .0001f);
  MOPPE_CHECK_NEAR (cast (79999.f * u::m, -2.f * u::m), near, .0001f);
  MOPPE_CHECK_NEAR (cast (-1.f * u::m, 79998.f * u::m), near, .0001f);
  MOPPE_CHECK_NEAR (cast (80015.f * u::m, 14.f * u::m), near, .0001f);
}

MOPPE_TEST (builders_can_carry_a_site_frame_across_either_seam) {
  mov::TrunkField field;
  field.set_trunks ({ upright (-5.f, 513.f, .3f * u::m) },
                    plan_extent (250.f * u::m, 500.f * u::m));
  const auto eye = position (Vec3 (245, 0, 13));
  const auto pier = upright (-2.f, 513.f, .3f * u::m);
  field.append_trunks ({ &pier, 1 });
  field.focus (eye);
  const auto post = upright (251.f, -487.f, .3f * u::m);
  field.set_tile_trunks (7, { &post, 1 });
  field.focus (eye);
  MOPPE_CHECK (probe (field, 245.5f, 13.f).hit);
  MOPPE_CHECK (probe (field, 248.5f, 13.f).hit);
  MOPPE_CHECK (probe (field, 251.5f, 13.f).hit);
  const auto gathered = field.gather (eye, 10.f * u::m);
  MOPPE_CHECK (gathered.size () == 3);
  for (const auto& trunk : gathered)
    MOPPE_CHECK ((trunk.root - eye).magnitude () < 7.f * u::m);
}

MOPPE_TEST (trunk_field_replaces_tile_boxes_across_resident_seam_cells) {
  mov::TrunkField field;
  field.set_trunks ({}, plan_extent (512.f * u::m, 512.f * u::m));
  const auto post = [] (float x) {
    mov::SolidBox box;
    box.center = position (Vec3 (x, 1, 4));
    box.half_extents = spatial_extent_in_metres (Vec3 (.25f, 1, .25f));
    return box;
  };
  const auto key = std::numeric_limits<std::uint64_t>::max ();
  field.append_boxes (std::array { post (2) });
  field.set_tile_boxes (key, std::array { post (508), post (6), post (8) });
  field.set_tile_boxes (7, std::array { post (10) });
  const auto eye = position (Vec3 (0, 1, 4));
  field.focus (eye);
  MOPPE_CHECK (probe (field, -3.5f, 4).hit);
  const auto revision = field.box_revision ();
  const auto stamp = field.revision ();

  field.set_tile_boxes (key, std::array { post (526), post (12) });
  MOPPE_CHECK (field.box_revision () == revision + 1);
  MOPPE_CHECK (
    field.changed_since (stamp, plan (post (508).center), 1.f * u::m));
  MOPPE_CHECK (
    field.changed_since (stamp, plan (post (14).center), 1.f * u::m));
  MOPPE_CHECK (
    !field.changed_since (stamp, plan (post (160).center), 1.f * u::m));
  MOPPE_CHECK (field.resident_cells () == 1);
  MOPPE_CHECK (!probe (field, -3.5f, 4).hit);
  MOPPE_CHECK (!probe (field, 6.5f, 4).hit);
  MOPPE_CHECK (probe (field, 14.5f, 4).hit);
  const auto boxes = field.gather_boxes (eye, 16.f * u::m);
  MOPPE_CHECK (boxes.size () == 4);
  MOPPE_CHECK (x_of (boxes[0].center) == 2.f * u::m);
  MOPPE_CHECK (x_of (boxes[1].center) == 10.f * u::m);
  MOPPE_CHECK (x_of (boxes[2].center) == 14.f * u::m);
  MOPPE_CHECK (x_of (boxes[3].center) == 12.f * u::m);

  field.set_tile_boxes (key, {});
  field.set_tile_boxes (key, {});
  MOPPE_CHECK (field.box_revision () == revision + 2);
  MOPPE_CHECK (
    !field.changed_since (stamp, plan (post (160).center), 1.f * u::m));
  MOPPE_CHECK (!probe (field, 14.5f, 4).hit);
  MOPPE_CHECK (probe (field, 2.5f, 4).hit);
  MOPPE_CHECK (probe (field, 10.5f, 4).hit);
}

MOPPE_TEST (trunk_field_removes_empty_dynamic_cell_body_on_harvest) {
  mov::TrunkField field;
  field.set_trunks ({}, plan_extent (1000.0f * u::m, 1000.0f * u::m));

  mov::Trunk tree = upright (10.0f, 10.0f, 0.3f * u::m);
  tree.tree_index = 42;
  const std::array<mov::Trunk, 1> tile_trunks { tree };
  field.set_tile_trunks (7, tile_trunks);
  field.focus (position (Vec3 (10.0f, 0.0f, 10.0f)));
  MOPPE_CHECK (field.trunk_count () == std::size_t { 1 });
  MOPPE_CHECK (field.resident_cells () == std::size_t { 1 });
  MOPPE_CHECK (probe (field, 10.5f, 10.0f).hit);

  MOPPE_CHECK (field.remove_tree (42));
  MOPPE_CHECK (field.trunk_count () == std::size_t { 0 });
  MOPPE_CHECK (field.resident_cells () == std::size_t { 0 });
  MOPPE_CHECK (!probe (field, 10.5f, 10.0f).hit);
}

MOPPE_TEST (trunk_field_guards_degenerate_trunks_and_queries) {
  mov::TrunkField field;
  std::vector<mov::Trunk> trunks { upright (0.0f, 0.0f, 0.0f * u::m),
                                   upright (5.0f, 0.0f, 0.3f * u::m) };
  field.set_trunks (std::move (trunks), plan_extent (0.0f * u::m, 0.0f * u::m));
  field.focus (position (Vec3 (0.0f, 0.0f, 0.0f)));
  MOPPE_CHECK (!probe (field, 0.2f, 0.0f).hit);
  MOPPE_CHECK (probe (field, 5.5f, 0.0f).hit);

  const position_t nan_pos =
    position (Vec3 (std::numeric_limits<float>::quiet_NaN (), 0.0f, 0.0f));
  field.focus (nan_pos);
  MOPPE_CHECK (field.gather (nan_pos, 10.0f * u::m).empty ());
  MOPPE_CHECK (
    field.gather (position (Vec3 (0.0f, 0.0f, 0.0f)), -5.0f * u::m).empty ());
  MOPPE_CHECK (!field
                  .collide (position (Vec3 (5.0f, 1.0f, 0.0f)),
                            position (Vec3 (5.0f, 2.0f, 0.0f)),
                            0.0f * u::m)
                  .hit);
  MOPPE_CHECK (
    !field
       .cast_down (position (Vec3 (5.0f, 5.0f, 0.0f)), 0.2f * u::m, 0.0f * u::m)
       .hit);
  const meters_t nan_m = std::numeric_limits<float>::quiet_NaN () * u::m;
  MOPPE_CHECK (!field
                  .collide (position (Vec3 (5.0f, 1.0f, 0.0f)),
                            position (Vec3 (5.0f, 2.0f, 0.0f)),
                            nan_m)
                  .hit);
  MOPPE_CHECK (!field.cast_down (nan_pos, 0.2f * u::m, 5.0f * u::m).hit);
  MOPPE_CHECK (
    !field.cast_down (position (Vec3 (5.0f, 5.0f, 0.0f)), 0.2f * u::m, nan_m)
       .hit);
  MOPPE_CHECK_NEAR (field
                      .cast_mover (nan_pos,
                                   displacement (Vec3 (0, 0.5f, 0)),
                                   displacement (Vec3 (0, 1.5f, 0)),
                                   0.3f * u::m,
                                   displacement (Vec3 (1, 0, 0)))
                      .numerical_value_in (one),
                    1.0f,
                    1e-6f);
}

MOPPE_TEST (the_lens_parts_trees_while_the_rider_still_hits_them) {
  using Sweep = mov::TrunkField::Sweep;
  mov::TrunkField field;
  const auto eye = position (Vec3 (2, 1, 2));
  const auto ray = displacement (Vec3 (0, 0, 10));
  const auto cast = [&] (Sweep sweep) {
    return field.cast_mover (eye, {}, {}, .45f * u::m, ray, sweep)
      .numerical_value_in (one);
  };
  auto tree = upright (2.f, 4.f, .28f * u::m);
  tree.tree_index = 9;
  const auto post = upright (2.f, 10.f, .2f * u::m);
  field.set_trunks ({ post, tree }, plan_extent (1000.f * u::m, 1000.f * u::m));
  field.focus (eye);
  MOPPE_CHECK_NEAR (cast (Sweep::body), .127f, .006f);
  MOPPE_CHECK_NEAR (cast (Sweep::lens), .735f, .006f);
  MOPPE_CHECK (field.remove_tree (9));

  tree.tree_index = 81;
  field.set_tile_trunks (3, std::span (&tree, 1));
  MOPPE_CHECK_NEAR (cast (Sweep::body), .127f, .006f);
  MOPPE_CHECK_NEAR (cast (Sweep::lens), .735f, .006f);

  mov::SolidBox wall;
  wall.center = position (Vec3 (2, 2, 7));
  wall.half_extents = spatial_extent_in_metres (Vec3 (2, 2, .5f));
  field.append_boxes (std::span (&wall, 1));
  field.focus (eye);
  MOPPE_CHECK_NEAR (cast (Sweep::lens), .405f, .006f);
  MOPPE_CHECK (probe (field, 2.45f, 4.f).hit);
  field.evict_tile_trunks (3);
  MOPPE_CHECK_NEAR (cast (Sweep::body), .405f, .006f);
}

MOPPE_TEST (trunk_field_visits_periodic_trees_including_streamed_removals) {
  mov::TrunkField field;
  auto resident = upright (998.f, 4.f, .2f * u::m);
  resident.tree_index = 7;
  field.set_trunks ({ resident }, plan_extent (1000.f * u::m, 1000.f * u::m));
  auto streamed = upright (3.f, 4.f, .3f * u::m);
  streamed.tree_index = 32;
  field.set_tile_trunks (9, std::span (&streamed, 1));
  const position_t eye = position ({ 1, 2, 4 });
  const auto collect = [&] {
    std::vector<mov::Trunk> seen;
    field.visit (eye, 10.f * u::m, [&] (const mov::Trunk& trunk) {
      seen.push_back (trunk);
    });
    return seen;
  };
  const auto before = collect ();
  MOPPE_CHECK (before.size () == 2);
  MOPPE_CHECK (before[0].tree_index == 7 && before[1].tree_index == 32);
  MOPPE_CHECK (x_of (before[0].root) == -2.f * u::m);
  MOPPE_CHECK (x_of (before[1].root) == 3.f * u::m);
  MOPPE_CHECK (field.remove_tree (32));
  const auto after = collect ();
  MOPPE_CHECK (after.size () == 1 && after[0].tree_index == 7);
  MOPPE_CHECK (field.resident_cells () == 0);
}
