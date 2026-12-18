#include <moppe/game/sauna_performance.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/game/world_places.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace bath_view {
    namespace at = sauna_layout;
    constexpr auto mm = .001f * u::m;
    const auto up = unit_direction (Vec3 (0, 1, 0));
    const auto along_x = [] (const SaunaSite& hut) {
      const auto& f = direction_value (hut.forward);
      return unit_direction (Vec3 (f[2], 0.f, -f[0]));
    };
    Mat4 axes (const SaunaSite& hut) {
      return Mat4::basis (direction_value (along_x (hut)),
                          Vec3 (0, 1, 0),
                          direction_value (hut.forward));
    }

    void stroke (const SaunaModel& model,
                 render::Renderer& r,
                 const render::MeshTransform& frame,
                 const SaunaRoom& room,
                 std::uint64_t id) {
      const auto ladle = sauna_ladle (room.dip, room.heat.water_fill ());
      model.draw_dipper (
        r, { frame.local * ladle.grip, frame.origin }, id, ladle.fill);
    }
  }

  void WorldPlaces::sauna_obstacles (mov::TrunkField& field) const {
    if (!sauna)
      return;
    using namespace bath_view;
    std::vector<mov::SolidBox> boxes;
    const auto box = [&] (int x, int z, int w, int d, int h, int base = 0) {
      boxes.push_back ({ .center = sauna->world (
                           displacement (x * mm, (base + h / 2) * mm, z * mm)),
                         .x_axis = along_x (*sauna),
                         .z_axis = sauna->forward,
                         .half_extents = spatial_extent_in_metres (
                           Vec3 (w * .0005f, h * .0005f, d * .0005f)) });
    };
    // Walls stop at the two jambs. Keep real clearance for the capsule.
    box (-2325, 0, 150, 3800, 2580);
    box (4485, 0, 150, 3800, 3020);
    box (1080, -1825, 6660, 150, 3120);
    box (320, 1825, 5140, 150, 3020);
    box (4120, 1825, 500, 150, 3020);
    box (2350, -595, 120, 2290, 2360);
    box (2350, 1600, 120, 300, 2360);
    box (3420, -1440, 1750, 430, 455);
    // The loft is a second collider above the ground, so another
    // player can still walk below it in the same frame.
    box (60, 0, 4600, 3460, 100, 2360);
    box (2300, -1280, 95, 900, 740, 2460);
    box (2300, 880, 95, 1760, 740, 2460);
    box (2300, -405, 95, 868, 740, 2460);
    box (-2320, 0, 160, 3820, 1570, 2360);
    for (int z : { -1820, 1820 })
      box (0, z, 4610, 160, 2060, 2360);
    box (1690, -1350, 1020, 923, 2180, 2460);
    box (2830, -405, 843, 785, 2290);
    box (-710, -1100, 3040, 1320, 490);
    box (-710, -1410, 3040, 680, 910);
    box (1690, -1120, 1000, 1110, 980);
    box (1960, 220, 450, 640, 660);
    box (-1420, 2180, 1130, 460, 750);
    box (-540, 2570, 390, 390, 480);
    // The veranda returns around the west corner. Leave the landing
    // and both approaches to the block and the door unobstructed.
    box (-4370, 3495, 170, 170, 2290);
    box (4490, 3450, 170, 170, 2420);
    box (1570, 3450, 170, 170, 2420);
    box (-4370, 2030, 170, 170, 2440);
    box (-2847, 3123, 477, 470, 540);
    for (const auto& chair : sauna_chairs ()) {
      const auto oriented = [&] (direction_t v) {
        const auto& f = direction_value (v);
        return unit_direction (direction_value (along_x (*sauna)) * f[0] +
                               direction_value (sauna->forward) * f[2]);
      };
      boxes.push_back ({ .center = sauna->world (chair.cushion -
                                                 along (chair.facing, 60 * mm)),
                         .x_axis = oriented (chair.across ()),
                         .z_axis = oriented (chair.facing),
                         .half_extents = spatial_extent_in_metres (
                           Vec3 (.305f, .52f, .396f)) });
    }
    boxes.push_back (
      { .center =
          sauna->world (at::grill + displacement (400 * mm, -90 * mm, 0 * mm)),
        .x_axis = along_x (*sauna),
        .z_axis = sauna->forward,
        .half_extents = spatial_extent_in_metres (Vec3 (1.f, .46f, .58f)) });
    sauna->append_landing (boxes);
    for (auto& b : boxes)
      b.center = at_height (terrain::wrap (plan (b.center), layout.period),
                            y_of (b.center));
    field.append_boxes (boxes);
  }

  void WorldPlaces::sauna_doors (mov::TrunkField& field,
                                 bool entry,
                                 bool inner) const {
    if (!sauna)
      return;
    using namespace bath_view;
    std::array<mov::SolidBox, 2> leaves;
    std::size_t n = 0;
    for (bool outer : { true, false }) {
      if (!(outer ? entry : inner))
        continue;
      const auto pivot = outer ? at::threshold : at::inner_sill;
      auto p = sauna->world (pivot + displacement (0 * mm, 1010 * mm, 0 * mm));
      leaves[n++] = {
        .center = at_height (terrain::wrap (plan (p), layout.period), y_of (p)),
        .x_axis = outer ? along_x (*sauna) : -sauna->forward,
        .z_axis = outer ? sauna->forward : along_x (*sauna),
        .half_extents = spatial_extent_in_metres (Vec3 (.475f, 1.01f, .036f))
      };
    }
    field.set_tile_boxes (landscape_trunks + 1, std::span (leaves).first (n));
  }

  void WorldPlaces::draw_sauna (render::Renderer& r,
                                const FrameView& frame,
                                const SaunaRoom& room,
                                bool shadows) const {
    if (!sauna)
      return;
    const auto eye = frame.camera.position;
    const auto position =
      terrain::nearest_image (sauna->at, eye, layout.period);
    const auto d = (position - eye).magnitude ();
    if (d > 650.f * u::m)
      return;
    const render::MeshTransform basis { bath_view::axes (*sauna), position };
    const auto& heat = room.heat;
    SaunaPose pose {
      .door =
        smoothstep (0, 1, room.door.numerical_value_in (one)) * proportion[one],
      .entry = smoothstep (0, 1, room.entry.numerical_value_in (one)) *
               proportion[one],
      .foyer = smoothstep (0, 1, room.foyer.numerical_value_in (one)) *
               proportion[one],
      .upstairs = room.upstairs,
      .water = heat.water_fill (),
      .splits = heat.splits,
      .rounds = heat.stack,
      .logs = heat.logs (),
      .dipper = !room.pouring (),
      .lamp = true,
      .draft = heat.draft_open,
      .landing = sauna->landing,
      .temperature = heat.bench,
    };
    pose.stove = room.stove;
    pose.sleeping = room.bedding;
    for (int i = 0; i < SaunaPack::count; ++i)
      pose.occupied[i] = room.peg_taken (i);
    const auto local = sauna->local (eye, layout.period);
    // A close orbit can pass through the loft. Keep the slab lifted even
    // there, but preserve the ceiling for first person and film inserts.
    const bool orbit = frame.visibility.cutaway && room.under_roof;
    pose.cutaway =
      !shadows &&
      (orbit || (room.revealed () && !sauna_layout::indoors (local)));
    pose.uncover = smoothstep (0, .66f, room.inside.numerical_value_in (one)) *
                   proportion[one];
    if (orbit && !shadows) {
      pose.uncover = 1.f * proportion[one];
      if (!room.climbing () && room.area != SaunaArea::loft) {
        const auto across = x_of (local) - sauna_layout::partition;
        const auto behind = room.area == SaunaArea::hot ? across : -across;
        pose.partition_fade =
          .86f * smoothstep (0, .8f, meters_value (behind)) * proportion[one];
      }
    }
    constexpr std::uint64_t id = 0x250000000ULL;
    sauna_model.draw (r, basis, pose, d, shadows ? 0 : id);
    if (room.pouring () && d < 40.f * u::m)
      bath_view::stroke (sauna_model, r, basis, room, shadows ? 0 : id + 22);
  }

  void WorldPlaces::light_sauna (FrameView& frame,
                                 const SaunaRoom& room,
                                 SceneLights& lights) const {
    if (!sauna)
      return;
    auto site = *sauna;
    const auto& eye = frame.camera.position;
    site.at = terrain::nearest_image (site.at, eye, layout.period);
    if ((site.at - eye).magnitude () > 100.f * u::m)
      return;
    auto& l = frame.lighting;
    const auto& heat = room.heat;
    const auto t = seconds_value (frame.environment.time);
    const auto flicker = .93f + .065f * std::sin (14.2f * t) +
                         .09f * std::sin (8.8f * t + .7f) +
                         .04f * std::sin (19.8f * t + 2.4f);
    const auto flame = heat.flame.numerical_value_in (one) * flicker +
                       heat.embers.numerical_value_in (one) * .19f;
    const auto source = [&] (displacement_t p,
                             direction_t dir,
                             meters_t reach,
                             DisplayColor colour,
                             scale_factor_t power) {
      const auto a = site.world (p);
      lights.add ({ a,
                    dir,
                    reach,
                    colour,
                    render::LocalLight::Shape::spill,
                    power,
                    {},
                    false });
    };
    using namespace bath_view;
    const auto side = along_x (site);
    const auto lamp = site.world (at::lamp);
    if (l.lamp_reach <= meters_t {} ||
        (eye - lamp).magnitude () < (eye - l.lamp_position).magnitude ()) {
      l.lamp_position =
        site.world (at::lamp + displacement (-115 * mm, -80 * mm, 216 * mm));
      l.lamp_reach = 2.67f * u::m;
      l.lamp_color = DisplayColor (.568f, .351f, .165f);
    }
    const auto amber = DisplayColor (1.f, .76f, .44f);
    // Soft fill reflected back off the slats. Modest cool light from
    // both windows keeps the room's darkest boards legible at dusk.
    const auto sky = l.daylight.numerical_value_in (one);
    source (displacement (-1320 * mm, 1950 * mm, -1590 * mm),
            site.forward,
            3.8f * u::m,
            DisplayColor (.65f, .81f, 1.f),
            (.007f + .035f * sky) * scale_factor[one]);
    source (displacement (-920 * mm, 1600 * mm, 1580 * mm),
            -site.forward,
            4.f * u::m,
            DisplayColor (.65f, .76f, .99f),
            (.008f + .038f * sky) * scale_factor[one]);
    source (at::sconce + displacement (0 * mm, -140 * mm, 130 * mm),
            -up,
            2.64f * u::m,
            amber,
            .22f * scale_factor[one]);
    source (at::porch_light - along (up, 117 * mm),
            -up,
            2.92f * u::m,
            DisplayColor (1.f, .789f, .52f),
            .231f * scale_factor[one]);
    // The pane becomes a broad source for the outdoor seats.
    source (displacement (-1510 * mm, 1560 * mm, 1990 * mm),
            unit_direction (normalized (
              direction_value (site.forward - 1.27f * side - .57f * up))),
            3.86f * u::m,
            DisplayColor (1.f, .75f, .49f),
            (.078f + .024f * flame) * scale_factor[one]);
    // A concealed light below the upper seat grazes the lower step.
    source (displacement (-710 * mm, 687 * mm, -975 * mm),
            -up,
            1.83f * u::m,
            DisplayColor (1.f, .696f, .35f),
            .122f * scale_factor[one]);
    if (flame > .005f) {
      lights.add (
        { site.world (at::firebox + displacement (0 * mm, 80 * mm, 155 * mm)),
          site.forward,
          2.45f * u::m,
          { 1.f, .64f, .31f },
          render::LocalLight::Shape::fire,
          .62f * flame * scale_factor[one],
          {},
          false });
      source (at::stones + displacement (-120 * mm, 220 * mm, 0 * mm),
              -side,
              2.9f * u::m,
              amber,
              .033f * flame * scale_factor[one]);
    }
    source (at::entry_lamp - along (side, 116 * mm),
            -side,
            2.78f * u::m,
            DisplayColor (1.f, .724f, .394f),
            .157f * scale_factor[one]);
    if (room.upstairs > proportion_t {} || !room.revealed ()) {
      source (at::loft_lamp + along (site.forward, 80 * mm),
              site.forward,
              3.45f * u::m,
              DisplayColor (1.f, .743f, .43f),
              .220f * scale_factor[one]);
      // The lantern throws a smaller pool up the gable, lighting the
      // copper dogs from below without lifting the whole room.
      source (at::loft_lamp + displacement (60 * mm, 125 * mm, 220 * mm),
              unit_direction (normalized (
                direction_value (up - .73f * site.forward + .27f * side))),
              1.87f * u::m,
              DisplayColor (1.f, .68f, .32f),
              .103f * scale_factor[one]);
    }
    const auto open = smoothstep (0, 1, room.entry.numerical_value_in (one));
    if (open > .01f)
      source (at::threshold + displacement (0 * mm, 450 * mm, -100 * mm),
              site.forward,
              2.6f * u::m,
              amber,
              open * (.12f + .17f * flame) * scale_factor[one]);
  }
}
