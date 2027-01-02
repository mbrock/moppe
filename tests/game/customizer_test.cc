#include <tests/test.hh>

#include <moppe/game/affordances.hh>
#include <moppe/game/bike_model.hh>
#include <moppe/game/companionship.hh>
#include <moppe/game/customizer.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/input_frame_adapter.hh>
#include <moppe/game/pickup_model.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/platform/input.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/hiker_model.hh>
#include <moppe/shared/model_mesh.hh>
#include <moppe/terrain/water_view.hh>
#include <moppe/terrain/world_recipe.hh>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace {
  using namespace moppe;
  using namespace moppe::game;

  bool near_color (const DisplayColor& a,
                   const DisplayColor& b,
                   proportion_t eps = 0.03f * proportion[one]) {
    const proportion_t dr = std::fabs (a.red - b.red) * proportion[one];
    const proportion_t dg = std::fabs (a.green - b.green) * proportion[one];
    const proportion_t db = std::fabs (a.blue - b.blue) * proportion[one];
    return dr <= eps && dg <= eps && db <= eps;
  }

  DisplayColor vertex_color (const render::Vertex& v) noexcept {
    return {
      static_cast<float> (v.color.r) / 255.0f,
      static_cast<float> (v.color.g) / 255.0f,
      static_cast<float> (v.color.b) / 255.0f,
    };
  }
}

MOPPE_TEST (customization_avatar_slots_and_fixed_materials) {
  AvatarCustomization custom =
    AvatarCustomization::from_outfit (Outfit::blue_jacket);
  MOPPE_CHECK (custom.nearest_outfit () == Outfit::blue_jacket);

  // Switch individual slots and verify primary + shaded variants follow.
  custom.skin = 4;
  custom.hair = 2;
  custom.cap = 1;
  custom.jacket = 7; // Lingonberry
  custom.trousers = 3;
  custom.pack = 2;

  const DisplayColor fallback (0.11f, 0.22f, 0.33f);
  const DisplayColor expected_jacket =
    customization_palettes::jackets ()[7].colour;
  const DisplayColor actual_jacket = custom.paint_for ("jacket", fallback);
  const DisplayColor actual_jacket_dark =
    custom.paint_for ("jacket_dark", fallback);
  const proportion_t tight = 0.001f * proportion[one];
  MOPPE_CHECK (near_color (actual_jacket, expected_jacket, tight));
  MOPPE_CHECK (actual_jacket_dark.red < actual_jacket.red);
  MOPPE_CHECK (custom.nearest_outfit () == Outfit::berry_jacket);

  // Fixed materials (eyes, glint, leather, buckles) must stay untouched.
  MOPPE_CHECK (
    near_color (custom.paint_for ("eye", fallback), fallback, tight));
  MOPPE_CHECK (
    near_color (custom.paint_for ("glint", fallback), fallback, tight));
  MOPPE_CHECK (
    near_color (custom.paint_for ("buckle", fallback), fallback, tight));
  MOPPE_CHECK (
    near_color (custom.paint_for ("leather", fallback), fallback, tight));
}

MOPPE_TEST (customization_build_changes_the_fit_but_keeps_hands_and_boots) {
  const auto k = pose_avatar (WalkerPose {}, 0.f * u::s);
  AvatarCustomization style;
  style.neckerchief = Neckerchief::Ember;
  const figure::ScopedAvatar guard (&style);
  render::DrawList trail;
  figure::draw (trail, k, Outfit::blue_jacket);
  const auto& base = trail.vertices ();
  for (const auto build :
       { Physique::Lean, Physique::Broad, Physique::Stocky }) {
    style.physique = build;
    render::DrawList dl;
    figure::draw (dl, k, Outfit::blue_jacket);
    const auto& v = dl.vertices ();
    MOPPE_CHECK (v.size () == base.size ());
    std::size_t changed = 0, hand = 0, boot = 0;
    // Up to the first optional beard, the fully equipped hiker uses
    // the source mesh's exact corner order.
    const auto triangles = figure::triangles ();
    const auto vertices = figure::vertices ();
    const auto count = hiker_model::beard.first_triangle * 3;
    MOPPE_CHECK (v.size () >= count);
    for (std::size_t i = 0; i < count; ++i) {
      const auto& a = base[i];
      const auto& b = v[i];
      const float delta = length (Vec3 (a.px - b.px, a.py - b.py, a.pz - b.pz));
      if (delta > .01f)
        ++changed;
      const auto bone = vertices[triangles[i / 3].vertex[i % 3]].bone[0];
      if (bone == figure::foot || bone == figure::foot + 1) {
        ++boot;
        MOPPE_CHECK (delta < .0001f);
      }
      if (bone == figure::hand || bone == figure::hand + 1) {
        ++hand;
        MOPPE_CHECK (delta < .0001f);
      }
    }
    MOPPE_CHECK (boot > 100 && hand > 100 && changed > 1000);
  }
}

MOPPE_TEST (customization_hides_all_head_variants_and_stows_the_pack) {
  AvatarCustomization a;
  a.neckerchief = Neckerchief::Ember;
  const figure::ScopedAvatar guard (&a);
  auto k = pose_avatar (WalkerPose {}, 0.f * u::s);
  const auto count = [&] (bool headless) {
    const figure::ScopedHeadless view (headless);
    render::DrawList dl;
    figure::draw (dl, k, Outfit::blue_jacket);
    return dl.vertices ().size ();
  };
  const auto body = count (true);
  a.hairstyle = HairStyle::Cropped;
  a.facial_hair = FacialHair::Shaven;
  const auto plain = count (false);
  for (auto style : { HairStyle::Cap, HairStyle::Swept, HairStyle::Tied }) {
    a.hairstyle = style;
    a.eyewear = Eyewear::Shades;
    a.facial_hair = FacialHair::Goatee;
    MOPPE_CHECK (count (true) == body);
    MOPPE_CHECK (count (false) > plain);
  }
  const auto full = count (false);
  k.wearing_pack = false;
  MOPPE_CHECK (count (false) < full);
  const auto seated = count (false);
  MOPPE_CHECK (count (true) == body);
  a.neckerchief = Neckerchief::None;
  MOPPE_CHECK (count (false) < seated);
  MOPPE_CHECK (count (true) == body);
  // Only the lap and arms may enter a first-person cab view.
  const auto limbs = hiker_model::arms.triangle_count +
                     hiker_model::legs.triangle_count +
                     hiker_model::fingers.triangle_count;
  MOPPE_CHECK (body == (limbs + hiker_model::boots.triangle_count) * 3);
  k.skates = true;
  MOPPE_CHECK (count (true) ==
               (limbs + hiker_model::skates.triangle_count) * 3);
}

MOPPE_TEST (customization_scoped_avatar_nesting) {
  AvatarCustomization custom =
    AvatarCustomization::from_outfit (Outfit::berry_jacket);
  custom.jacket = 3; // Sun Ochre
  const DisplayColor ochre = customization_palettes::jackets ()[3].colour;

  AvatarSkeleton skel;
  skel.pelvis = position (Vec3 (0, 0.9f, 0));
  skel.waist = position (Vec3 (0, 1.05f, 0));
  skel.chest = position (Vec3 (0, 1.35f, 0));
  skel.neck = position (Vec3 (0, 1.50f, 0));
  skel.head = position (Vec3 (0, 1.65f, 0));

  render::DrawList dl_custom;
  {
    const figure::ScopedAvatar guard (&custom);
    figure::draw (dl_custom, skel, Outfit::blue_jacket);
  }
  render::DrawList dl_peer;
  {
    const figure::ScopedAvatar outer (&custom);
    const figure::ScopedAvatar peer_guard (nullptr);
    figure::draw (dl_peer, skel, Outfit::blue_jacket);
  }

  const proportion_t tol = 0.03f * proportion[one];
  bool custom_has_ochre = false;
  for (const render::Vertex& v : dl_custom.vertices ()) {
    if (near_color (vertex_color (v), ochre, tol)) {
      custom_has_ochre = true;
      break;
    }
  }
  bool peer_has_ochre = false;
  for (const render::Vertex& v : dl_peer.vertices ()) {
    if (near_color (vertex_color (v), ochre, tol)) {
      peer_has_ochre = true;
      break;
    }
  }
  MOPPE_CHECK (custom_has_ochre);
  MOPPE_CHECK (!peer_has_ochre);
}

MOPPE_TEST (customization_vehicle_per_machine_and_paint_remap) {
  VehicleCustomization vc;
  MOPPE_CHECK (vc.starting_vehicle == Machine::pickup);
  MOPPE_CHECK (!vc.active ().has_visual_override ());
  MOPPE_CHECK (
    !model_mesh::paint_style_for (&vc.active (), model_mesh::PaintTarget::Body)
       .has_value ());
  MOPPE_CHECK (
    !model_mesh::paint_style_for (&vc.active (), model_mesh::PaintTarget::Wheel)
       .has_value ());

  // Customize only the pickup; jeep remains untouched factory stock.
  VehiclePaint& pickup_paint = vc.active ();
  pickup_paint.paint = 2; // Racing Red
  pickup_paint.finish = PaintFinish::Metallic;
  pickup_paint.rims = RimStyle::RallyGold;
  pickup_paint.touch ();
  MOPPE_CHECK (pickup_paint.revision == 1u);
  MOPPE_CHECK (pickup_paint.has_visual_override ());
  MOPPE_CHECK (!vc.of (Machine::jeep).has_visual_override ());

  const auto body_style =
    model_mesh::paint_style_for (&pickup_paint, model_mesh::PaintTarget::Body);
  const auto wheel_style =
    model_mesh::paint_style_for (&pickup_paint, model_mesh::PaintTarget::Wheel);
  MOPPE_CHECK (body_style.has_value ());
  MOPPE_CHECK (wheel_style.has_value ());

  // Record pickup body stock vs custom painted: body panels turn red while
  // dark tires/chassis and bright neutral chrome remain intact.
  render::DrawList dl_stock;
  model_mesh::record (dl_stock, pickup_model::body, false, nullptr);
  render::DrawList dl_red;
  model_mesh::record (dl_red, pickup_model::body, false, &*body_style);
  MOPPE_CHECK (dl_stock.vertices ().size () == dl_red.vertices ().size ());

  std::size_t blue_stock = 0;
  std::size_t red_custom = 0;
  std::size_t chrome_unchanged = 0;
  for (std::size_t i = 0; i < dl_stock.vertices ().size (); ++i) {
    const DisplayColor s = vertex_color (dl_stock.vertices ()[i]);
    const DisplayColor c = vertex_color (dl_red.vertices ()[i]);
    if (s.blue > s.red + 0.25f)
      ++blue_stock;
    if (c.red > c.blue + 0.25f && s.blue > s.red + 0.25f)
      ++red_custom;
    if (s.red > 0.78f && s.green > 0.78f && s.blue > 0.78f &&
        near_color (s, c, 0.03f * proportion[one]))
      ++chrome_unchanged;
  }
  MOPPE_CHECK (blue_stock > 100u);
  MOPPE_CHECK (red_custom > 100u);
  MOPPE_CHECK (chrome_unchanged > 50u);

  // Record pickup wheel stock vs Rally Gold rims: dark rubber tyre stays dark
  // while the steel rim turns gold.
  render::DrawList dl_wheel_stock;
  model_mesh::record (dl_wheel_stock, pickup_model::wheel, false, nullptr);
  render::DrawList dl_wheel_gold;
  model_mesh::record (dl_wheel_gold, pickup_model::wheel, false, &*wheel_style);
  MOPPE_CHECK (dl_wheel_stock.vertices ().size () ==
               dl_wheel_gold.vertices ().size ());

  std::size_t tyre_dark_kept = 0;
  std::size_t rim_gold_painted = 0;
  const DisplayColor gold =
    customization_palettes::rim_swatch (RimStyle::RallyGold);
  for (std::size_t i = 0; i < dl_wheel_stock.vertices ().size (); ++i) {
    const DisplayColor s = vertex_color (dl_wheel_stock.vertices ()[i]);
    const DisplayColor c = vertex_color (dl_wheel_gold.vertices ()[i]);
    if (s.red < 0.12f && s.green < 0.12f && s.blue < 0.12f && c.red < 0.12f)
      ++tyre_dark_kept;
    if (near_color (c, gold, 0.05f * proportion[one]))
      ++rim_gold_painted;
  }
  MOPPE_CHECK (tyre_dark_kept > 50u);
  MOPPE_CHECK (rim_gold_painted > 20u);
}

MOPPE_TEST (motocross_repaint_keeps_the_race_plates_and_running_gear) {
  model_mesh::PaintStyle paint;
  paint.body_colour = DisplayColor (0.03f, 0.96f, 0.25f);
  for (const auto& mesh : { bike_model::chassis,
                            bike_model::steering,
                            bike_model::fork_sliders,
                            bike_model::helmet }) {
    const auto stock = model_mesh::prepare (mesh);
    const auto green = model_mesh::prepare (mesh, &paint);
    MOPPE_CHECK (green.vertices.size () == stock.vertices.size ());
    bool changed = false;
    bool plate = false;
    for (std::size_t i = 0; i < stock.vertices.size (); ++i) {
      const auto a = vertex_color (stock.vertices[i]);
      const auto b = vertex_color (green.vertices[i]);
      if (near_color (a, b)) {
        plate |= a.red > .88f && a.green > .88f && a.blue > .80f;
        continue;
      }
      // Only the two orange plastics, including their shaded returns.
      MOPPE_CHECK (a.red > .70f && a.green < .40f && a.blue < .10f);
      MOPPE_CHECK (b.green > b.red && b.green > b.blue);
      changed = true;
    }
    MOPPE_CHECK (changed && plate);
  }
  paint.target = model_mesh::PaintTarget::Wheel;
  paint.rims = RimStyle::RallyGold;
  for (const auto& mesh : { bike_model::front_wheel, bike_model::rear_wheel }) {
    const auto stock = model_mesh::prepare (mesh);
    const auto gold = model_mesh::prepare (mesh, &paint);
    MOPPE_CHECK (stock.vertices.size () == gold.vertices.size ());
    bool rim = false;
    bool spokes = false;
    for (std::size_t i = 0; i < stock.vertices.size (); ++i) {
      const auto a = vertex_color (stock.vertices[i]);
      const auto b = vertex_color (gold.vertices[i]);
      if (a.red > .65f || a.red < .18f) {
        MOPPE_CHECK (near_color (a, b));
        spokes |= a.red > .65f;
      } else {
        rim |= !near_color (a, b);
      }
    }
    MOPPE_CHECK (rim && spokes);
  }
}

MOPPE_TEST (every_season_starts_as_a_hiker) {
  for (int month = 1; month <= 12; ++month) {
    const auto look =
      AvatarCustomization::for_season (season_for_month (month));
    MOPPE_CHECK (look.kind == AvatarKind::Hiker);
    MOPPE_CHECK (look.dressed ().hairstyle == HairStyle::Cap);
    if (month < 3 || month == 12) {
      MOPPE_CHECK (look.nearest_outfit () == Outfit::blue_jacket);
      MOPPE_CHECK (look.cloak == Cloak::Saffron);
      MOPPE_CHECK (look.neckerchief == Neckerchief::Ember);
      continue;
    }
    const auto expected = month < 6   ? Outfit::green_jacket
                          : month < 9 ? Outfit::ochre_jacket
                                      : Outfit::rust_jacket;
    MOPPE_CHECK (look.nearest_outfit () == expected);
    if (month >= 6 && month <= 8)
      MOPPE_CHECK (look.eyewear == Eyewear::Shades);
    if (month >= 9)
      MOPPE_CHECK (look.cloak == Cloak::Pine);
  }
}

MOPPE_TEST (customization_randomize_produces_valid_indices) {
  PlayerCustomization pc;
  for (std::uint32_t seed = 1; seed <= 12; ++seed) {
    pc.avatar.randomize (seed);
    MOPPE_CHECK (pc.avatar.skin < customization_palettes::skins ().size ());
    MOPPE_CHECK (pc.avatar.hair < customization_palettes::hairs ().size ());
    MOPPE_CHECK (pc.avatar.cap < customization_palettes::caps ().size ());
    MOPPE_CHECK (pc.avatar.jacket < customization_palettes::jackets ().size ());
    MOPPE_CHECK (pc.avatar.trousers <
                 customization_palettes::trousers ().size ());
    MOPPE_CHECK (pc.avatar.pack < customization_palettes::packs ().size ());

    MOPPE_CHECK (pc.avatar.physique < Physique::Count);
    MOPPE_CHECK (pc.avatar.hairstyle < HairStyle::Count);
    MOPPE_CHECK (pc.avatar.facial_hair < FacialHair::Count);
    MOPPE_CHECK (pc.avatar.eyewear < Eyewear::Count);
    MOPPE_CHECK (pc.avatar.neckerchief < Neckerchief::Count);
    MOPPE_CHECK (pc.avatar.cloak < Cloak::Count);

    pc.vehicle.randomize (seed * 37u);
    MOPPE_CHECK (pc.vehicle.active ().paint <
                 customization_palettes::vehicle_paints ().size ());
    MOPPE_CHECK (pc.vehicle.active ().paint != 0u);
  }
}

MOPPE_TEST (customization_frames_the_hiker_clear_of_the_garage) {
  WorldParams params;
  params.resolution = 32;
  params.map_size = spatial_extent_in_metres (Vec3 (320, 320, 320));
  params.water_level = 50.0f * u::m;
  const terrain::WorldRecipe recipe =
    terrain::make_world_recipe (params.map_size,
                                params.resolution,
                                terrain::Seed { 99u },
                                params.water_level,
                                terrain::TerrainGenerationProfile::Smoke);
  const terrain::TerrainDomain domain (
    params.resolution, params.resolution, params.map_size);
  map::SurfaceGeometry surface (domain);
  auto& elev = spatial::get<terrain::surface_elevation> (surface);
  std::ranges::fill (elev, terrain::surface_elevation_point (80.0f * u::m));
  map::rebuild_geometry (surface);
  terrain::WaterSheets water (domain);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (50.0f * u::m));
  spatial::get<terrain::surface_elevation> (water)[0] =
    terrain::surface_elevation_point (81.f * u::m);
  map::SurfaceReadings readings (domain);
  terrain::TrailNetwork trails { .domain = domain,
                                 .use = terrain::TrailUseMap (domain) };
  Hydrology hydro {
    terrain::FloodField { .surface = terrain::FloodSurface (domain) },
    terrain::LakeCensus {},
    terrain::DrainageGraph { .readings = terrain::DrainageReadings (domain) },
    terrain::RiverNetwork {}
  };
  GeneratedWorld generated (params,
                            recipe,
                            std::move (surface),
                            std::move (hydro),
                            std::move (water),
                            std::move (trails),
                            std::move (readings),
                            terrain::RoadNetwork {},
                            ForestPlan {});

  // At the player's original position the hiker fits, but the
  // camera would back through a wall when switching to the vehicle.
  mov::TrunkField trunks;
  trunks.set_trunks ({}, plan_extent (320.f * u::m, 320.f * u::m));
  mov::SolidBox wall;
  wall.center = position (Vec3 (131, 81.5f, 135));
  wall.half_extents = spatial_extent_in_metres (Vec3 (5, 1.5f, .1f));
  trunks.append_boxes ({ &wall, 1 });
  WorldGround ground { params, generated, trunks };
  GameSession session (params, generated.surface ());
  session.set_mode (Doing::on_foot ());
  const auto base = position (Vec3 (128, 80, 128));
  ground.land_relief = 400.f * u::m;
  auto winter = ground;
  winter.winter = true;
  const auto pond = plan_position (0.f * u::m, 0.f * u::m);
  MOPPE_CHECK (!ground.frozen_water (pond));
  MOPPE_CHECK (winter.frozen_water (pond));
  MOPPE_CHECK (ground.snow_cover (plan (base)) == proportion_t {});
  MOPPE_CHECK (winter.snow_cover (plan (base)) == 1.f * proportion[one]);
  const auto sun = unit_direction (Vec3 (0, 0, 1));
  session.walker ().spawn (base, sun);
  MOPPE_CHECK (session.walker ().can_ski (winter.surface (),
                                          winter.snow_cover (plan (base))));
  // Walk from a thawed patch towards snow. The same winter cover down
  // in the valley must not change the player's chosen clothes.
  {
    auto alpine = winter;
    alpine.land_relief = 45.f * u::m;
    alpine.snow_melt.add (base, 3.f * u::m);
    MOPPE_CHECK (alpine.snow_cover (plan (base)) == proportion_t {});
    auto& climb = session.logic ().m_hiking;
    const auto original = session.logic ().m_customization.avatar;
    const auto pace = velocity (Vec3 (0, 0, 3));
    climb.step (winter, base, pace, 2.f * u::s);
    climb.step (alpine, base, {}, 2.f * u::s);
    MOPPE_CHECK (session.logic ().worn_avatar () == original);
    climb.step (alpine, base, pace, .3f * u::s);
    MOPPE_CHECK (climb.strap_pull () > proportion_t {});
    MOPPE_CHECK (session.logic ().worn_avatar () == original);
    climb.step (alpine, base, pace, .32f * u::s);
    const auto peer = Companionship::snapshot_of (session, {}, false);
    MOPPE_CHECK (peer.walker &&
                 peer.walker->adjusting_pack > .99f * proportion[one]);
    MOPPE_CHECK (peer.customization &&
                 peer.customization->avatar.preset == Hiking::preset);
    MOPPE_CHECK (peer.customization->avatar.cloak == Cloak::None);
    climb.step (alpine, base, pace, 1.f * u::s);
    MOPPE_CHECK (session.logic ().worn_avatar () == Hiking::kit (original));
    MOPPE_CHECK (session.logic ().m_customization.avatar == original);
    MOPPE_CHECK (climb.strap_pull () == proportion_t {});
    climb.step (winter, base, pace, .1f * u::s);
    MOPPE_CHECK (session.logic ().worn_avatar () == original);
    climb.step (alpine, base, pace, 2.f * u::s);
    climb.choose_manually ();
    climb.step (alpine, base, pace, 2.f * u::s);
    MOPPE_CHECK (session.logic ().worn_avatar () == original);
    climb.step (winter, base, pace, .1f * u::s);
  }
  CustomizerScreen screen;
  PlayerCustomization clothes;
  const auto parked = session.pickup ().position ();
  screen.begin (session, ground, sun, clothes, false);
  const position_t stand = session.walker ().position ();
  MOPPE_CHECK (length (plan (stand - base)) > 2.f * u::m);
  const auto lens = [&] {
    return screen.camera (
      session, ground, clothes, 640.f * u::pt, 360.f * u::pt);
  };
  const auto full = lens ();
  const auto tap = [&] (platform::Key key) {
    return screen.handle_key (key, true, clothes);
  };
  using platform::Key;
  // Wrap to the portrait controls and step back to the full-length
  // ones. The turn to show the pack belongs to the preview alone.
  const auto outfit = clothes.avatar;
  tap (Key::Down);
  for (auto size : { AvatarSize::Big,
                     AvatarSize::Giant,
                     AvatarSize::Colossal,
                     AvatarSize::Tiny,
                     AvatarSize::Small,
                     AvatarSize::Normal }) {
    MOPPE_CHECK (tap (Key::Right).avatar_changed);
    MOPPE_CHECK (clothes.avatar.size == size);
    MOPPE_CHECK (clothes.avatar.vehicle_scale (Machine::rally_car) ==
                 clothes.avatar.scale ());
    MOPPE_CHECK (clothes.avatar.vehicle_scale (Machine::school_bus) ==
                 1.f * scale_factor[one]);
  }
  tap (Key::Up);
  MOPPE_CHECK (tap (Key::Right).avatar_changed && clothes.avatar.gardener ());
  FrameView try_on {};
  try_on.actors.walker = walker_pose (session.walker ());
  try_on.actors.walker->adjusting_pack = 1.f * proportion[one];
  screen.stage_preview (try_on, clothes.avatar, ground);
  MOPPE_CHECK (try_on.actors.walker->adjusting_pack == 0.f * proportion[one]);
  tap (Key::R);
  screen.tick (.8f * u::s);
  MOPPE_CHECK (screen.focus (lens ()).focus_distance <
               .5f * screen.focus (full).focus_distance);
  MOPPE_CHECK (tap (Key::G).avatar_changed);
  MOPPE_CHECK (clothes.avatar.kind == AvatarKind::Santa);
  MOPPE_CHECK (clothes.avatar.dressed ().hairstyle == HairStyle::Yule);
  tap (Key::C);
  MOPPE_CHECK (screen.snow_scene ());
  const auto opening = lens ();
  screen.tick (3.f * u::s);
  screen.stage_preview (try_on, clothes.avatar, ground);
  MOPPE_CHECK (try_on.actors.walker->point_hand[1] == 1.f * proportion[one]);
  const auto travel = plan (lens ().position - opening.position);
  MOPPE_CHECK (length (travel) > 1.f * u::m);
  screen.tick (5.f * u::s);
  MOPPE_CHECK (!screen.snow_scene ());
  tap (Key::C);
  MOPPE_CHECK (!tap (Key::Escape).finished && !screen.snow_scene ());
  MOPPE_CHECK (tap (Key::G).avatar_changed);
  MOPPE_CHECK (clothes.avatar.kind == AvatarKind::Elf);
  MOPPE_CHECK (clothes.avatar.dressed ().facial_hair == FacialHair::Shaven);
  MOPPE_CHECK (tap (Key::G).avatar_changed && clothes.avatar == outfit);
  screen.tick (.8f * u::s);
  tap (Key::Up);
  const auto leather = clothes.avatar.paint_for ("leather", {});
  MOPPE_CHECK (tap (Key::Right).avatar_changed);
  MOPPE_CHECK (clothes.avatar.paint_for ("leather", {}) != leather);
  tap (Key::Up);
  const auto iris = clothes.avatar.paint_for ("iris", {});
  MOPPE_CHECK (tap (Key::Right).avatar_changed);
  MOPPE_CHECK (clothes.avatar.paint_for ("iris", {}) != iris);
  for (int i = 0; i < 5; ++i) {
    tap (Key::Up);
    if (i == 2) {
      MOPPE_CHECK (tap (Key::Left).avatar_changed);
      MOPPE_CHECK (clothes.avatar.hairstyle == HairStyle::Yule);
      MOPPE_CHECK (tap (Key::Right).avatar_changed);
      MOPPE_CHECK (clothes.avatar.hairstyle == HairStyle::Cap);
    }
    MOPPE_CHECK (tap (Key::Right).avatar_changed);
    if (i == 0) {
      screen.tick (.8f * u::s);
      MOPPE_CHECK (screen.focus (lens ()).focus_distance <
                   .5f * screen.focus (full).focus_distance);
    }
  }
  MOPPE_CHECK (clothes.avatar.eyewear == Eyewear::Glasses);
  MOPPE_CHECK (clothes.avatar.facial_hair == FacialHair::Moustache);
  MOPPE_CHECK (clothes.avatar.hairstyle == HairStyle::Swept);
  MOPPE_CHECK (clothes.avatar.physique == Physique::Lean);
  MOPPE_CHECK (clothes.avatar.neckerchief == Neckerchief::Ember);
  tap (Key::Up);
  MOPPE_CHECK (tap (Key::Right).avatar_changed);
  MOPPE_CHECK (clothes.avatar.cloak == Cloak::Pine);
  screen.tick (.8f * u::s);
  FrameView frame {};
  frame.actors.walker = walker_pose (session.walker ());
  const auto original = session.walker ().heading ();
  screen.stage_preview (frame, clothes.avatar, ground);
  MOPPE_CHECK (frame.actors.preview_time == screen.preview_time ());
  MOPPE_CHECK (dot (direction_value (original),
                    direction_value (frame.actors.walker->heading)) < -.75f);
  MOPPE_CHECK (session.walker ().heading () == original);
  MOPPE_CHECK (tap (Key::Tab).tab_changed);
  screen.tick (.8f * u::s);
  MOPPE_CHECK (screen.focus (lens ()).far_strength < .01f * proportion[one]);
  screen.finish (session, ground, clothes);
  MOPPE_CHECK (session.walker ().position () == base);
  MOPPE_CHECK (session.walker ().heading () == sun);
  MOPPE_CHECK (session.pickup ().position () == parked);
  MOPPE_CHECK (session.logic ().m_doing == Doing::on_foot ());
  MOPPE_CHECK (clothes.avatar.eyewear == Eyewear::Glasses);

  // From the first outfit, wrap left to the hiking kit.
  const auto saved = clothes;
  clothes.avatar = {};
  clothes.avatar.skin = 2;
  screen.begin (session, ground, sun, clothes, false);
  tap (Key::Down);
  tap (Key::Down);
  MOPPE_CHECK (tap (Key::Left).avatar_changed);
  MOPPE_CHECK (clothes.avatar.kind == AvatarKind::Hiker);
  MOPPE_CHECK (clothes.avatar.nearest_outfit () == Outfit::pine_jacket);
  MOPPE_CHECK (clothes.avatar.skin == 2);
  MOPPE_CHECK (clothes.avatar.cloak == Cloak::Rust);
  MOPPE_CHECK (clothes.avatar.neckerchief == Neckerchief::Honey);
  screen.finish (session, ground, clothes);
  clothes = saved;

  // Previewing skis on grass must not equip them, even if the same
  // pocket would work on snow. A cast belongs to the original bank.
  Pack pack;
  pack.actions.push_back ({ .verb = Affordance::Verb::cast });
  const auto press = [&] (bool down, points_t x, points_t y) {
    return screen.handle_pointer_button (platform::PointerButton::Primary,
                                         down,
                                         x,
                                         y,
                                         912.f * u::pt,
                                         420.f * u::pt,
                                         clothes);
  };
  const auto click = [&] (points_t x, points_t y) {
    press (true, x, y);
    return press (false, x, y);
  };
  for (const auto* where : { &ground, &winter }) {
    screen.begin (session,
                  *where,
                  sun,
                  clothes,
                  false,
                  CustomizerScreen::Tab::Backpack,
                  pack);
    click (265.f * u::pt, 176.f * u::pt);
    frame.actors.walker = walker_pose (session.walker ());
    screen.stage_preview (frame, clothes.avatar, *where);
    MOPPE_CHECK (frame.actors.walker->runners.skiing ());
    MOPPE_CHECK (!session.walker ().skiing ());
    const auto use = click (210.f * u::pt, 374.f * u::pt);
    MOPPE_CHECK (use.finished == where->winter);
    MOPPE_CHECK ((use.use == WheelAction::skis) == where->winter);
    if (!where->winter) {
      click (250.f * u::pt, 110.f * u::pt);
      screen.stage_preview (frame, clothes.avatar, *where);
      MOPPE_CHECK (frame.actors.walker->rod.has_value ());
      const auto cast = tap (Key::E);
      MOPPE_CHECK (cast.finished && cast.offer &&
                   cast.offer->same_offer (pack.actions.front ()));
    }
    screen.finish (session, *where, clothes);
    MOPPE_CHECK (session.walker ().position () == base);
  }

  // Browsing a held item never sells it. Empty slots show where to
  // find it, even while a different item is ready to collect.
  pack.stock[Pack::fish] = 2;
  pack.gather = Affordance { .verb = Affordance::Verb::take_egg };
  using Tab = CustomizerScreen::Tab;
  screen.begin (session, ground, sun, clothes, false, Tab::Backpack, pack);
  click (135.f * u::pt, 240.f * u::pt);
  const auto egg = tap (Key::E);
  MOPPE_CHECK (egg.offer && egg.offer->verb == Affordance::Verb::take_egg);
  click (220.f * u::pt, 240.f * u::pt);
  MOPPE_CHECK (!click (210.f * u::pt, 374.f * u::pt).finished);
  MOPPE_CHECK (screen.tab () == Tab::Market);
  tap (Key::Right);
  MOPPE_CHECK (!tap (Key::E).finished);
  tap (Key::Left);
  MOPPE_CHECK (click (210.f * u::pt, 374.f * u::pt).sale == Pack::fish);
  click (95.f * u::pt, 110.f * u::pt);
  MOPPE_CHECK (screen.tab () == Tab::Backpack);
  MOPPE_CHECK (click (875.f * u::pt, 40.f * u::pt).finished);
  screen.finish (session, ground, clothes);

  // A letter opens its own story. The basket takes the selected kind
  // to the right stall, and Back retraces both steps without a sale.
  pack.letters = Letters ().read ();
  pack.items = { { "Egg", Pack::egg, 1 }, { "Perch", Pack::fish, 2 } };
  pack.stock[Pack::egg] = 1;
  pack.actions.push_back ({ .verb = Affordance::Verb::sit_bench });
  screen.begin (session, ground, sun, clothes, false, Tab::Backpack, pack);
  click (75.f * u::pt, 302.f * u::pt);
  MOPPE_CHECK (screen.tab () == Tab::Letters);
  const auto dawn = click (108.f * u::pt, 280.f * u::pt);
  MOPPE_CHECK (dawn.finished && dawn.letter == Letter::dawn);
  screen.finish (session, ground, clothes);
  screen.begin (session, ground, sun, clothes, false, Tab::Letters, pack);
  MOPPE_CHECK (tap (Key::E).letter == Letter::dawn);
  tap (Key::Escape);
  tap (Key::Right);
  tap (Key::E);
  MOPPE_CHECK (screen.tab () == Tab::Basket);
  click (310.f * u::pt, 252.f * u::pt);
  MOPPE_CHECK (!tap (Key::E).finished && screen.tab () == Tab::Market);
  MOPPE_CHECK (tap (Key::E).sale == Pack::fish);
  click (95.f * u::pt, 110.f * u::pt);
  MOPPE_CHECK (screen.tab () == Tab::Basket);
  tap (Key::Escape);
  MOPPE_CHECK (screen.tab () == Tab::Backpack);
  tap (Key::E);
  MOPPE_CHECK (screen.tab () == Tab::Basket);
  tap (Key::Escape);
  const auto sit = click (365.f * u::pt, 302.f * u::pt);
  MOPPE_CHECK (sit.offer && sit.offer->same_offer (pack.actions.back ()));
  screen.finish (session, ground, clothes);

  screen.begin (session, ground, sun, clothes, false);
  click (165.f * u::pt, 374.f * u::pt);
  const auto original_shirt = clothes.avatar.jacket;
  press (true, 295.f * u::pt, 200.f * u::pt);
  screen.handle_pointer_move (
    668.f * u::pt, 185.f * u::pt, 373.f * u::pt, -15.f * u::pt);
  MOPPE_CHECK (clothes.avatar.jacket == original_shirt);
  MOPPE_CHECK (press (false, 668.f * u::pt, 185.f * u::pt).avatar_changed);
  MOPPE_CHECK (clothes.avatar.jacket == 3);
  click (465.f * u::pt, 380.f * u::pt);
  MOPPE_CHECK (clothes.avatar.jacket == original_shirt);
  screen.tick (.8f * u::s);
  click (673.f * u::pt, 358.f * u::pt);
  const auto boots = clothes.avatar.leather;
  tap (Key::Right);
  MOPPE_CHECK (clothes.avatar.leather != boots);
  click (677.f * u::pt, 74.f * u::pt);
  const auto eyes = clothes.avatar.eyes;
  tap (Key::Right);
  MOPPE_CHECK (clothes.avatar.eyes != eyes);
  MOPPE_CHECK (screen.preview_style (clothes.avatar).eyewear == Eyewear::None);
  MOPPE_CHECK (clothes.avatar.eyewear == Eyewear::Glasses);
  MOPPE_CHECK (tap (Key::X).finished);
  screen.finish (session, ground, clothes);

  pack.stored = { Load::pail, Load::stone };
  screen.begin (session, ground, sun, clothes, false, Tab::Backpack, pack);
  tap (Key::Left);
  const auto lamp = tap (Key::E);
  MOPPE_CHECK (lamp.finished && lamp.toggle_flashlight);
  tap (Key::Down);
  tap (Key::Down);
  tap (Key::Down);
  MOPPE_CHECK (tap (Key::E).put_down == Load::stone);
  tap (Key::Left);
  MOPPE_CHECK (tap (Key::E).put_down == Load::pail);
  MOPPE_CHECK (tap (Key::X).tab_changed && screen.tab () == Tab::Avatar);
  screen.finish (session, ground, clothes);
}

MOPPE_TEST (pickup_carries_jeep_in_bed_load_and_unload) {
  WorldParams params;
  params.resolution = 32;
  params.map_size = spatial_extent_in_metres (Vec3 (320, 320, 320));
  params.water_level = 50.0f * u::m;
  const terrain::TerrainDomain domain (
    params.resolution, params.resolution, params.map_size);
  map::SurfaceGeometry surface (domain);
  auto& elev = spatial::get<terrain::surface_elevation> (surface);
  for (std::size_t i = 0; i < elev.size (); ++i)
    elev[i] = terrain::surface_elevation_point (80.0f * u::m);

  GameSession session (params, surface);

  const position_t base = position (Vec3 (128.0f, 80.0f, 128.0f));
  const direction_t heading = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
  session.pickup ().place (base, heading);
  // Jeep far away: cannot load yet.
  session.jeep ().place (position (Vec3 (128.0f, 80.0f, 100.0f)), heading);
  session.set_mode (Doing::driving (Machine::jeep));
  MOPPE_CHECK (!session.can_load_jeep_in_pickup ());

  // Pull up alongside the trailer, within reach of the bed.
  const position_t behind =
    session.pickup ().point (displacement (Vec3 (2.4f, 0.0f, -4.2f)));
  session.jeep ().place (behind, heading);
  MOPPE_CHECK (session.can_load_jeep_in_pickup ());

  const auto acts = affordances (session, surface, nullptr);
  bool has_load_verb = false;
  for (const Affordance& a : acts)
    if (a.verb == Affordance::Verb::load_jeep_in_pickup)
      has_load_verb = true;
  MOPPE_CHECK (has_load_verb);

  // Loading while driving the jeep places it in the pickup bed and moves the
  // driver into the pickup's seat.
  load_jeep_in_pickup (session);
  MOPPE_CHECK (session.jeep_in_pickup ());
  MOPPE_CHECK (session.logic ().m_doing == Doing::driving (Machine::pickup));
  MOPPE_CHECK (session.can_unload_jeep_from_pickup ());

  // Rendered bed pose sits snugly on the cargo bed floor at bed scale.
  const CarPose p_pose = pose (session.pickup ());
  const CarPose j_pose = jeep_in_pickup_pose (p_pose);
  MOPPE_CHECK (j_pose.scale == pickup_bed_jeep_scale);
  const displacement_t rel =
    quantity_cast<isq::displacement> (j_pose.position - p_pose.position);
  MOPPE_CHECK (rel.magnitude () < 2.2f * u::m);

  // On foot beside the pickup, F mounts the pickup (never the stowed jeep).
  session.set_mode (Doing::on_foot ());
  session.walker ().spawn (
    session.pickup ().point (displacement (Vec3 (2.0f, 0.0f, -1.2f))), heading);
  MOPPE_CHECK (session.mount_within_reach () == Machine::pickup);
  MOPPE_CHECK (session.can_unload_jeep_from_pickup ());

  // A restored load must not leave a second jeep at its old stand.
  const auto loaded = session.state ();
  unload_jeep_from_pickup (session, surface);
  session.restore (loaded);
  advance_game_session (params, surface, session, {}, seconds (1.f / 60));
  MOPPE_CHECK (session.jeep_in_pickup ());
  const mov::MoverScene scene (nullptr, session.physics ().id ());
  const auto roof = [&] {
    return scene.cast_down (
      position (Vec3 (130.4f, 84, 123.8f)), .18f * u::m, 5.f * u::m);
  };
  MOPPE_CHECK (!roof ().hit);

  // Unload places the jeep back on the ground behind the pickup.
  unload_jeep_from_pickup (session, surface);
  MOPPE_CHECK (!session.jeep_in_pickup ());
  MOPPE_CHECK (roof ().hit);
  const meters_t dist_after =
    quantity_cast<isq::displacement> (session.jeep ().position () -
                                      session.pickup ().position ())
      .magnitude ();
  MOPPE_CHECK (dist_after > 3.5f * u::m);
}

MOPPE_TEST (canteen_take_filter_then_drink_water) {
  WorldParams params;
  params.resolution = 32;
  params.map_size = spatial_extent_in_metres (Vec3 (320, 320, 320));
  params.water_level = 50.0f * u::m;
  const terrain::TerrainDomain domain (
    params.resolution, params.resolution, params.map_size);
  map::SurfaceGeometry surface (domain);
  auto& elev = spatial::get<terrain::surface_elevation> (surface);
  // Shore at x = 160 m: west is dry (60 m), east is a lake (40 m, water 50 m).
  for (int row = 0; row < domain.height (); ++row) {
    for (int col = 0; col < domain.width (); ++col) {
      const meters_t x = static_cast<float> (col) * domain.spacing_x ();
      const meters_t h = x >= 160.0f * u::m ? 40.0f * u::m : 60.0f * u::m;
      elev[static_cast<std::size_t> (row * domain.width () + col)] =
        terrain::surface_elevation_point (h);
    }
  }
  terrain::WaterSheets sheets (domain);
  auto& sheet_elev = spatial::get<terrain::surface_elevation> (sheets);
  for (std::size_t i = 0; i < sheet_elev.size (); ++i)
    sheet_elev[i] = terrain::surface_elevation_point (50.0f * u::m);

  GameSession session (params, surface);
  session.set_mode (Doing::on_foot ());
  session.logic ().m_health = 60.0f * health[one];

  Surroundings around {
    .world = &params,
    .surface = &surface,
    .water = terrain::WaterView (&sheets),
  };

  // Away from water: cannot take water.
  session.walker ().spawn (position (Vec3 (120.0f, 60.0f, 160.0f)),
                           unit_direction (Vec3 (1, 0, 0)));
  MOPPE_CHECK (!drinking_water_at_hand (session, around).has_value ());
  take_water (session, around);
  MOPPE_CHECK (session.logic ().m_canteen.state == Canteen::State::empty);

  // Step 1: at the shoreline, take raw water into the canteen.
  session.walker ().spawn (position (Vec3 (157.5f, 60.0f, 160.0f)),
                           unit_direction (Vec3 (1, 0, 0)));
  MOPPE_CHECK (drinking_water_at_hand (session, around).has_value ());
  take_water (session, around);
  MOPPE_CHECK (session.logic ().m_canteen.state == Canteen::State::raw);

  // Cannot drink unfiltered raw water directly!
  drink_water (session);
  MOPPE_CHECK (session.logic ().m_canteen.state == Canteen::State::raw);
  MOPPE_CHECK (session.logic ().m_canteen.drinks_taken == 0);

  // Step 2: filter the raw water and advance play time until clean.
  filter_water (session);
  MOPPE_CHECK (session.logic ().m_canteen.state == Canteen::State::filtering);
  // Still cannot drink while filtering is incomplete.
  session.logic ().m_total_time += 1.0f * u::s;
  tend_canteen (session);
  MOPPE_CHECK (session.logic ().m_canteen.state == Canteen::State::filtering);
  drink_water (session);
  MOPPE_CHECK (session.logic ().m_canteen.drinks_taken == 0);

  // Finish filtering.
  session.logic ().m_total_time += Canteen::filter_duration;
  tend_canteen (session);
  MOPPE_CHECK (session.logic ().m_canteen.state == Canteen::State::filtered);

  // Step 3: drink the clean filtered water — restores health and empties
  // canteen.
  drink_water (session);
  MOPPE_CHECK (session.logic ().m_canteen.state == Canteen::State::empty);
  MOPPE_CHECK (session.logic ().m_canteen.drinks_taken == 1);
  MOPPE_CHECK (session.logic ().m_health == 90.0f * health[one]);
}

MOPPE_TEST (f5_cycles_camera_and_headless_keeps_body_visible) {
  MOPPE_CHECK (platform::key_named ("F5") == platform::Key::F5);
  InputFrameAdapter adapter;
  adapter.key (platform::Key::F5, true);
  const InputFrame frame = adapter.take_frame (0.016f * u::s);
  MOPPE_CHECK (frame.cycle_camera);

  AvatarSkeleton skel;
  skel.pelvis = position (Vec3 (0, 0.9f, 0));
  skel.waist = position (Vec3 (0, 1.05f, 0));
  skel.chest = position (Vec3 (0, 1.35f, 0));
  skel.neck = position (Vec3 (0, 1.50f, 0));
  skel.head = position (Vec3 (0, 1.65f, 0));

  render::DrawList dl_full;
  figure::draw (dl_full, skel, Outfit::blue_jacket);

  render::DrawList dl_headless;
  {
    const figure::ScopedHeadless guard (true);
    figure::draw (dl_headless, skel, Outfit::blue_jacket);
  }

  // The cab view keeps arms and legs, free of the collar and headgear.
  MOPPE_CHECK (!dl_headless.vertices ().empty ());
  MOPPE_CHECK (dl_headless.vertices ().size () < dl_full.vertices ().size ());

  // Nested ScopedHeadless(false) restores the full figure (for peers).
  render::DrawList dl_peer;
  {
    const figure::ScopedHeadless outer (true);
    const figure::ScopedHeadless inner (false);
    figure::draw (dl_peer, skel, Outfit::blue_jacket);
  }
  MOPPE_CHECK (dl_peer.vertices ().size () == dl_full.vertices ().size ());
}
