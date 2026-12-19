#include "scene.hh"

#include "digger.hh"
#include "levels.hh"
#include "orchard.hh"
#include "person.hh"
#include "planting.hh"
#include "plot.hh"
#include "soil.hh"
#include "structures.hh"
#include "yard.hh"

#include <moppe/game/customization.hh>
#include <moppe/game/figure.hh>
#include <moppe/game/lawn.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/render/foliage_atlas.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/render/tree_archetypes.hh>
#include <moppe/render/tube.hh>

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace moppe::garden {
  using namespace render;

  namespace {
    constexpr float tau = std::numbers::pi_v<float> * 2;
    constexpr auto gold = DisplayColor (.98f, .76f, .25f);
    constexpr DisplayColor unchanged (1.f, 1.f, 1.f);

    // The survey stores one set of triangles and photos. Vary only the
    // simulated garden. Survey photographs and quantitative overlays must
    // stay comparable across dates.
    struct Palette {
      DisplayColor ground = unchanged, turf = unchanged;
      blend_weight_t spring {}, autumn {};

      explicit Palette (Date day) {
        using namespace std::chrono;
        const auto year = year_month_day (day).year ();
        auto fade = [&] (month_day start, month_day end) {
          auto first = sys_days (year / start);
          auto last = sys_days (year / end);
          return std::clamp (float ((day - first).count ()) /
                               float ((last - first).count ()),
                             0.f,
                             1.f);
        };
        auto winter = (1.f - fade (March / 12, May / 16) +
                       fade (September / 10, November / 24)) *
                      blend_weight[one];
        spring = (1.f - fade (May / 1, June / 8)) * blend_weight[one];
        autumn = fade (September / 1, October / 24) * blend_weight[one];
        ground = mix_display (unchanged, { 1.045f, .928f, .865f }, winter);
        turf = mix_display (unchanged, { 1.39f, .815f, 1.02f }, winter);
      }

      DisplayColor leaves (std::string_view kind = {}) const {
        if (kind == "spruce")
          return unchanged;
        auto summer = mix_display (unchanged, { 1.19f, 1.09f, .95f }, spring);
        auto fall = kind == "maple"   ? DisplayColor (2.29f, .84f, .75f)
                    : kind == "birch" ? DisplayColor (2.6f, 1.49f, .81f)
                    : kind == "oak"   ? DisplayColor (1.85f, .94f, .75f)
                    : kind == "plum"  ? DisplayColor (2.26f, .85f, .86f)
                    : kind == "fruit" ? DisplayColor (1.91f, .92f, .78f)
                                      : DisplayColor (2.14f, 1.18f, .76f);
        return mix_display (summer, fall, autumn);
      }
    };

    const TreeArchetypeLibrary& botanical_models () {
      static const auto models = build_tree_archetypes (4, 3);
      return models;
    }

    // The survey has no procedural forest. Let the individual yard trees
    // use the same cutout sprays and coverage-preserving mips as the game.
    TexturePtr leaf_atlas (Renderer& r) {
      auto atlas = build_foliage_atlas ();
      for (auto& level : atlas.albedo_mips) {
        for (std::size_t i = 0; i < level.size (); i += 4) {
          const auto light = std::min (255.f, 81.f + 1.12f * level[i]);
          const auto warm = (level[i + 1] - 127.f) * .27f;
          const auto wood = level[i + 2] / 255.f;
          level[i] = std::clamp (light + warm + wood * 30.f, 0.f, 255.f);
          level[i + 1] = light * (1.f - wood * .57f);
          level[i + 2] = std::min (255.f, light - warm);
        }
      }
      const auto size = int (atlas.size);
      return r.create_texture ({ size,
                                 size,
                                 TextureFormat::RGBA8,
                                 TextureFilter::Mipmap,
                                 TextureWrap::Clamp,
                                 4.f,
                                 std::span (atlas.albedo_mips).subspan (1) },
                               atlas.albedo_mips[0].data ());
    }

    bool between (const Tree& tree, position_t eye, position_t person) {
      const auto a = position_value (eye), b = position_value (person);
      const auto d = b - a;
      for (const auto& c : crowns (tree)) {
        const auto centre = position_value (c.centre);
        const auto s = std::clamp (
          dot (d, centre - a) / std::max (.01f, length2 (d)), 0.f, 1.f);
        auto u = a + d * s - centre;
        const auto r = displacement_value (c.radii);
        for (int j = 0; j < 3; ++j)
          u[j] /= std::max (.05f, r[j]);
        if (length2 (u) < .92f)
          return true;
      }
      return false;
    }

    void bark (DrawList& dl, const Texture* materials) {
      dl.material (0.f, .84f, 0.f);
      if (materials) {
        dl.set_texture (materials);
        dl.surface_detail (SurfaceDetail::Wood);
      }
    }

    // Every tree has a measured or annotated foot. Scale the game's
    // deciduous models to each stem and its two measured crown radii.
    void garden_tree (const TreeArchetypeLibrary& lib,
                      const Tree& t,
                      unsigned number,
                      DrawList& wood,
                      DrawList& leaves,
                      unsigned tier = 2) {
      // The district scan measures crown spread, without identifying
      // the species. Mix the two deciduous forms outside the inventory.
      const auto round = t.kind == "canopy" && number % 5 < 3;
      const bool brush = t.kind == "brush";
      auto species = t.kind == "oak" || t.kind == "maple" || round ||
                         (brush && number % 4 != 0)
                       ? ForestSpecies::Oak
                     : t.evergreen ()    ? ForestSpecies::Conifer
                     : t.kind == "fruit" ? ForestSpecies::Apple
                     : t.kind == "plum" || t.kind == "berry"
                       ? ForestSpecies::FellBirch
                       : ForestSpecies::Broadleaf;
      const auto variant = number % lib.variants;
      const auto slice = lib.slice_for (species, variant, tier);
      const auto base = position_value (t.foot);
      const float sin_a = std::sin (number * 2.4f);
      const float cos_a = std::cos (number * 2.4f);
      const auto bark = t.kind == "birch" ? DisplayColor (.76f, .74f, .68f)
                                          : DisplayColor (.32f, .23f, .16f);
      const auto thicket =
        mix_display ({ .23f, .34f, .17f },
                     { .39f, .46f, .22f },
                     (.5f + .5f * sin_a) * blend_weight[one]);
      const auto green = t.kind == "oak"     ? DisplayColor (.28f, .39f, .14f)
                         : brush             ? thicket
                         : t.evergreen ()    ? DisplayColor (.23f, .33f, .31f)
                         : round             ? DisplayColor (.29f, .39f, .16f)
                         : t.kind == "plum"  ? DisplayColor (.25f, .40f, .19f)
                         : t.kind == "maple" ? DisplayColor (.32f, .465f, .16f)
                         : t.kind == "berry" ? DisplayColor (.25f, .48f, .23f)
                         : t.kind == "fruit" ? DisplayColor (.325f, .54f, .19f)
                                             : DisplayColor (.31f, .44f, .19f);
      auto record =
        [&] (DrawList& dl, unsigned first, unsigned end, bool leaf) {
          const auto color = leaf ? green : bark;
          for (auto k = first; k < end; ++k) {
            const auto& v = lib.vertices[lib.indices[slice.first_index + k]];
            // The game's autumn apple mesh stores fruit with the wood.
            // A calendar-driven garden adds fruit on a separate pass.
            if (v.uv_meta[3] == float (TreePart::fruit))
              continue;
            const auto& pos = v.pos_scale;
            const auto& n = v.norm_ao;
            const auto rx = pos[3] < .5f ? t.trunk_radius : t.east_radius;
            const auto rz = pos[3] < .5f ? t.trunk_radius : t.north_radius;
            // Low regrowth forks near the ground. Keep the measured top.
            const auto y = brush ? pos[1] * (.16f + .84f * pos[1]) : pos[1];
            const auto p =
              Vec3 ((pos[0] * cos_a + pos[2] * sin_a) * meters_value (rx),
                    y * meters_value (t.height),
                    (pos[2] * cos_a - pos[0] * sin_a) * meters_value (rz));
            const auto seed = pos[3] > 1 ? pos[3] - 1 : v.uv_meta[0];
            const float c = (leaf ? .54f + .46f * n[3] : .24f + .76f * n[3]) *
                            (leaf ? .95f + .41f * seed : 1.f);
            if (leaf) {
              dl.wind (std::clamp (pos[1] * .33f, 0.f, .55f) * proportion[one]);
              dl.flutter (std::clamp (.66f * v.uv_meta[2], .02f, .9f) *
                          proportion[one]);
              if (tier == 2)
                dl.uv (v.uv_meta[0], v.uv_meta[1]);
            } else {
              dl.uv (v.uv_meta[0] * .81f, p[1] * .52f);
            }
            dl.color (color.red * c, color.green * c, color.blue * c);
            dl.normal (Vec3 (
              n[0] * cos_a + n[2] * sin_a, n[1], n[2] * cos_a - n[0] * sin_a));
            dl.vertex (base + p);
          }
        };
      record (wood, 0, slice.wood_index_count, false);
      record (leaves, slice.wood_index_count, slice.index_count, true);
    }

    void tube (DrawList& list, position_t a, position_t b, meters_t radius) {
      if (length2 (position_value (a) - position_value (b)) > 1e-8f)
        render::tube (list, a, b, radius, 6);
    }

    void far_tree (const Tree& t, DrawList& wood, DrawList& leaves) {
      const auto base = t.foot;
      wood.color (.34f, .25f, .18f);
      tube (wood,
            base,
            at_height (plan (base), y_of (base) + t.height * .6f),
            t.trunk_radius);
      const auto rad = Vec3 (meters_value (t.east_radius),
                             meters_value (t.height) * .32f,
                             meters_value (t.north_radius));
      const auto centre = position_value (base) + Vec3 (0, rad[1] * 2.12f, 0);
      const float light = .78f + .17f * std::sin (centre[0] + centre[2]);
      leaves.color (.32f * light, .445f * light, .22f * light);
      leaves.push ();
      leaves.translate (centre);
      leaves.scale (rad);
      leaves.sphere (1.f, 6, 4);
      leaves.pop ();
    }

    void add_canopy (Renderer& r,
                     auto& list,
                     const Tree& t,
                     const DrawList& leaves) {
      DrawList blossom, fruit;
      draw_orchard (blossom, fruit, t, leaves);
      list.push_back ({ t,
                        r.create_mesh (leaves),
                        blossom.empty () ? nullptr : r.create_mesh (blossom),
                        fruit.empty () ? nullptr : r.create_mesh (fruit) });
    }

    void trees (Renderer& r,
                const Survey& s,
                const Texture* atlas,
                auto& close,
                MeshPtr& trunks,
                MeshPtr& canopy,
                MeshPtr& far_trunks,
                MeshPtr& far_canopy) {
      const auto& lib = botanical_models ();
      DrawList wood, leaves;
      bark (wood, surface_detail (r));
      leaves.set_texture (atlas);
      leaves.state ().cull = false;
      wood.begin (Prim::Triangles);
      leaves.begin (Prim::Triangles);
      unsigned i = 0;
      constexpr auto street_radius = 137.f * u::m;
      constexpr auto blocks_radius = 236.f * u::m;
      auto distance = [] (const Tree& t) {
        return length (plan (t.foot) - plan_position (0, 0));
      };
      for (const auto& t : s.trees) {
        if (t.local || t.evergreen ()) {
          DrawList part;
          part.set_texture (atlas);
          part.state ().cull = false;
          part.begin (Prim::Triangles);
          garden_tree (lib, t, i++, wood, part);
          part.end ();
          add_canopy (r, close, t, part);
        } else if (distance (t) < street_radius)
          garden_tree (lib, t, i++, wood, leaves);
      }
      leaves.end ();
      leaves.set_texture (nullptr);
      leaves.begin (Prim::Triangles);
      for (const auto& t : s.trees) {
        const auto dist = distance (t);
        if (!t.local && !t.evergreen () && dist >= street_radius &&
            dist < blocks_radius)
          garden_tree (lib, t, i++, wood, leaves, 1);
      }
      wood.end ();
      leaves.end ();
      trunks = r.create_mesh (wood);
      canopy = r.create_mesh (leaves);
      wood.clear ();
      leaves.clear ();
      wood.begin (Prim::Triangles);
      for (const auto& t : s.trees)
        if (!t.local && !t.evergreen () && distance (t) >= blocks_radius)
          far_tree (t, wood, leaves);
      wood.end ();
      far_trunks = r.create_mesh (wood);
      far_canopy = r.create_mesh (leaves);
    }

    ShadowCascade cascade (position_t focus, meters_t radius, direction_t dir) {
      const auto ray = direction_value (dir);
      const auto reach = meters_value (radius);
      auto light = Mat4::look_at (ray * (4.f * reach), Vec3 (), Vec3 (0, 1, 0));
      auto local =
        Mat4::ortho (-reach, reach, -reach, reach, reach * .25f, reach * 8.f) *
        light;
      return { local * Mat4::translation (-position_value (focus)),
               local,
               focus,
               radius };
    }

    void line (DrawList& ink,
               const Survey& s,
               plan_position_t a,
               plan_position_t b,
               meters_t radius,
               meters_t rise) {
      auto d = b - a;
      int count = std::max (1, int (meters_value (length (d)) * 2));
      auto p = s.on_ground (a, rise);
      for (int i = 1; i <= count; ++i) {
        auto q = s.on_ground (a + d * (float (i) / count), rise);
        tube (ink, p, q, radius);
        p = q;
      }
    }

    void rain_marks (DrawList& ink,
                     const Survey& s,
                     const Plan& layout,
                     const Proposal& p,
                     const View& view,
                     meters_t width) {
      const auto c = catchment (s, p, view.rain, layout);
      if (c.roof.empty ())
        return;
      const auto stroke = std::clamp (width, .013f * u::m, .095f * u::m);
      const auto up = displacement ({}, stroke * 1.35f + .035f * u::m, {});
      auto edge = moved (c.corners.back (), up);
      ink.color (.06f, .60f, .84f);
      for (auto corner : c.corners) {
        auto q = moved (corner, up);
        tube (ink, edge, q, stroke * 1.48f);
        edge = q;
      }
      // A broken line is a possible downpipe, not an installed fitting.
      const auto a = moved (c.eave, up), b = moved (c.rim, up);
      const bool downhill = c.fall > meters_t {};
      if (!downhill)
        ink.color (1.f, .46f, .28f);
      const auto n =
        std::clamp (int (meters_value ((a - b).magnitude ()) * 3), 5, 64);
      auto point = [&] (float t) {
        return moved (a, (b - a) * std::clamp (t, 0.f, 1.f));
      };
      const auto phase =
        downhill ? std::fmod (seconds_value (view.elapsed) * .94f, 1.f) : 0.f;
      for (int j = 0; j <= n; ++j) {
        const auto start = (j - 1 + phase) / n;
        tube (ink, point (start), point (start + .61f / n), stroke * 1.88f);
      }
      const auto radius = p.width * .533f;
      auto ring = [&] (meters_t height, DisplayColor colour) {
        ink.color (colour);
        auto at = [&] (int j) {
          auto angle = tau * j / 36.f;
          return moved (s.on_ground (p.at, height),
                        displacement (radius * std::cos (angle),
                                      {},
                                      radius * std::sin (angle)));
        };
        auto prev = at (0);
        for (int j = 1; j <= 36; ++j) {
          auto next = at (j);
          tube (ink, prev, next, stroke);
          prev = next;
        }
      };
      ring (p.height, { .96f, .95f, .84f });
      if (view.mode != Mode::plan) {
        ring (p.tap_height (), { .96f, .72f, .28f });
        ring (c.waterline, { .25f, .87f, .98f });
      }
    }

    void rectangle (DrawList& dl,
                    const Survey& site,
                    const Proposal& p,
                    meters_t radius,
                    meters_t lift) {
      auto a = p.point (-.5f, -.5f), b = p.point (.5f, -.5f);
      auto c = p.point (.5f, .5f), d = p.point (-.5f, .5f);
      line (dl, site, a, b, radius, lift);
      line (dl, site, b, c, radius, lift);
      line (dl, site, c, d, radius, lift);
      line (dl, site, d, a, radius, lift);
    }

  }

  DisplayColor sun_colour (hours_t time) {
    constexpr DisplayColor ramp[] = {
      { .165f, .205f, .36f }, { .20f, .39f, .58f }, { .19f, .62f, .62f },
      { .60f, .75f, .43f },   { .96f, .82f, .31f }, { 1.f, .55f, .21f },
      { .86f, .27f, .18f }
    };
    float u = std::clamp (time.numerical_value_in (si::hour) / 2.f, 0.f, 6.f);
    int i = std::min (5, int (u));
    return mix_display (ramp[i], ramp[i + 1], (u - i) * blend_weight[one]);
  }

  DisplayColor change_colour (hours_t delta) {
    // Indigo for less light, pale stone at zero, amber for more.
    // First marks at a quarter hour so smaller losses are still visible.
    constexpr DisplayColor ramp[] = {
      { .075f, .136f, .38f }, { .13f, .38f, .69f }, { .30f, .64f, .81f },
      { .55f, .76f, .84f },   { .79f, .80f, .72f }, { .93f, .80f, .46f },
      { 1.f, .69f, .19f },    { .97f, .43f, .10f }, { .77f, .18f, .061f }
    };
    const auto h = delta.numerical_value_in (si::hour);
    auto x = std::clamp (
      4.f + std::copysign (std::sqrt (std::abs (h) * 4.f), h), 0.f, 8.f);
    int i = std::min (7, int (x));
    return mix_display (ramp[i], ramp[i + 1], (x - i) * blend_weight[one]);
  }

  DisplayColor route_colour (meters_t distance) {
    constexpr DisplayColor ramp[] = {
      { .11f, .38f, .41f }, { .20f, .57f, .54f }, { .57f, .71f, .49f },
      { .83f, .77f, .43f }, { .88f, .58f, .33f }, { .79f, .39f, .29f },
      { .57f, .26f, .32f }
    };
    auto u = std::clamp (scalar_value (distance / (10.f * u::m)), 0.f, 6.f);
    auto i = std::min (5, int (u));
    return mix_display (ramp[i], ramp[i + 1], (u - i) * blend_weight[one]);
  }

  void Scene::load (Renderer& r, Survey& s, Shade& shade) {
    const auto& dir = s.directory;
    auto image = [&] (const std::string& name) {
      auto photo = read_photo (dir / (name + ".rgb"));
      m_images.push_back (r.create_texture ({ photo.width,
                                              photo.height,
                                              TextureFormat::RGB8,
                                              TextureFilter::Mipmap,
                                              TextureWrap::Clamp,
                                              4.f },
                                            photo.rgb.data ()));
      return m_images.back ().get ();
    };
    auto mesh =
      [&] (std::string name, std::string texture = "", bool reference = false) {
        auto data = read_mesh (dir / (name + ".mesh"));
        if (!texture.empty ())
          data.runs.front ().texture = image (texture);
        if (reference)
          for (auto& v : data.vertices) {
            v.lit = 0;
            v.fogged = 0;
          }
        return r.create_indexed_mesh (data);
      };
    if (!s.local_plot ()) {
      m_land[0] =
        mesh ("plot", fs::exists (dir / "lawn.rgb") ? "lawn" : "plot");
      if (fs::exists (dir / "grass.mesh"))
        m_grass = mesh ("grass");
      if (fs::exists (dir / "bank-leaves.mesh"))
        m_bank_leaves = mesh ("bank-leaves");
      if (fs::exists (dir / "bank-flowers.mesh"))
        m_bank_flowers = mesh ("bank-flowers");
      m_land[1] = mesh ("local", "local");
      m_land[2] = mesh ("blocks", "blocks");
      m_land[3] = mesh ("region", "region");
      m_city[0] =
        mesh ("street", fs::exists (dir / "street.rgb") ? "street" : "");
      m_city[1] = mesh ("district");
      m_city[2] = mesh ("skyline");
      if (fs::exists (dir / "facade.mesh"))
        m_facade = mesh ("facade", "facade");
      m_aerial = mesh ("plot", "aerial", true);
      m_drone = mesh ("plot", "drone", true);
      if (!s.scan_date.empty ())
        m_scan = mesh ("scan", "scan", true);
    } else {
      m_images.push_back (lawn_tile (r));
      m_land[0] =
        r.create_indexed_mesh (plot_land (s, m_images.back ().get ()));
      if (!s.buildings.empty () || !s.hardscape.empty ())
        m_materials.load (r, !s.buildings.empty ());
      if (s.has_structures ())
        m_city[0] = r.create_indexed_mesh (fixed_structures (s, m_materials));
    }
    m_leaf_atlas = leaf_atlas (r);
    trees (r,
           s,
           m_leaf_atlas.get (),
           m_local,
           m_trunks,
           m_canopy,
           m_far_trunks,
           m_far_canopy);
    const auto* detail = s.places.empty () ? nullptr : image ("places");
    if (detail && fs::exists (dir / "places-summer.mesh")) {
      auto herbs = read_mesh (dir / "places-summer.mesh");
      herbs.runs.front ().texture = detail;
      m_summer = r.create_indexed_mesh (herbs);
    }
    for (auto& part : yard (s, shade, surface_detail (r))) {
      if (part.textured)
        part.mesh.runs.front ().texture = detail;
      if (part.leaf >= 0) {
        m_door[part.leaf] = r.create_indexed_mesh (part.mesh);
        continue;
      }
      auto& parts = part.roof ? m_roofs : m_parts;
      parts.push_back (r.create_indexed_mesh (part.mesh));
    }
    for (const auto& bed : shade.beds ()) {
      DrawList surface;
      draw_soil (surface, s, Proposal::measured (s, bed));
      m_beds.push_back ({ bed, r.create_mesh (surface) });
    }
    if (!s.local_plot ()) {
      DrawList herbs, flowers;
      game::lawn::verge (
        herbs,
        flowers,
        s.yard,
        [&] (auto p) { return s.level (p); },
        [&] (auto p) {
          return s.parcel.contains (p) && s.clear (p, .16f * u::m);
        });
      if (!herbs.empty ())
        m_herbs = r.create_mesh (herbs);
      if (!flowers.empty ())
        m_blossom = r.create_mesh (flowers);
    }
    DrawList litter;
    fallen_leaves (litter, s);
    if (!litter.empty ())
      m_litter = r.create_mesh (litter);
  }

  void Scene::heat (Renderer& r, const Survey& s, const SunMap& map) {
    DrawList dl;
    dl.state ().cull = false;
    dl.lit (false);
    dl.fogged (false);
    dl.begin (Prim::Quads);
    // Adjacent tiles meet at exactly the same terrain height. The bed
    // overlays are clipped to each rotated box, above its soil.
    const auto h = map.step * .5f;
    const auto colour = [&] (const Cell& cell) {
      return map.comparing ? change_colour (cell.change)
                           : sun_colour (cell.sun);
    };
    for (const auto& cell : map.cells) {
      dl.color (colour (cell));
      for (auto delta : { plan_displacement (-h, -h),
                          plan_displacement (-h, h),
                          plan_displacement (h, h),
                          plan_displacement (h, -h) })
        dl.vertex (s.on_ground (plan (cell.point) + delta, .049f * u::m));
    }
    for (const auto& b : map.beds) {
      auto surface = Proposal::measured (s, b.bed);
      surface.existing = b.measured;
      surface.width = surface.soil_width ();
      surface.depth = surface.soil_depth ();
      const auto corner = [&] (int i, int j) {
        dl.vertex (at_height (surface.point (i / 3.f - .5f, j / 3.f - .5f),
                              y_of (b.bed.soil) + .008f * u::m));
      };
      for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) {
          dl.color (colour (b.readings[i + 3 * j]));
          corner (i, j);
          corner (i, j + 1);
          corner (i + 1, j + 1);
          corner (i + 1, j);
        }
    }
    dl.end ();
    m_hours = r.create_mesh (dl);
  }

  void Scene::levels (Renderer& r, const Survey& s) {
    if (m_levels_ready)
      return;
    const auto lines = contours (s);
    // Flat strips with a small overlap keep the lines continuous around a
    // corner. Bake a narrow walking stroke and a wider map stroke once.
    for (unsigned index = 0; index < m_levels.size (); ++index) {
      DrawList ink;
      ink.state ().cull = false;
      ink.lit (false);
      ink.fogged (false);
      ink.begin (Prim::Quads);
      const auto width = (index == 0 ? .022f : .127f) * u::m;
      for (const auto& c : lines) {
        const auto dir = c.b - c.a;
        const auto step = dir * scalar_value (width / length (dir));
        const auto across = plan_displacement (-z_of (step), x_of (step));
        const auto a = c.a - step * .42f, b = c.b + step * .42f;
        const auto h = c.elevation - s.datum;
        auto ribbon =
          [&] (proportion_t scale, meters_t rise, DisplayColor colour) {
            auto v = across * scale.numerical_value_in (one);
            ink.color (colour);
            for (auto point : { a + v, a - v, b - v, b + v })
              ink.vertex (at_height (point, h + rise));
          };
        auto thickness = (c.major ? 1.f : .53f) * proportion[one];
        ribbon (thickness, .051f * u::m, { .075f, .20f, .18f });
        ribbon (thickness * .56f,
                .058f * u::m,
                c.major ? DisplayColor (.98f, .82f, .46f)
                        : DisplayColor (.76f, .93f, .83f));
      }
      ink.end ();
      if (!ink.empty ())
        m_levels[index] = r.create_mesh (ink);
    }
    m_levels_ready = true;
  }

  void Scene::access (Renderer& r, const Survey& s, const Access& paths) {
    DrawList dl;
    dl.state ().cull = false;
    dl.lit (false);
    dl.fogged (false);
    dl.begin (Prim::Quads);
    auto h = Access::pitch * .5f;
    for (const auto& cell : paths.cells ()) {
      if (!cell.inside || cell.blocked)
        continue;
      dl.color (cell.previous < 0 ? DisplayColor (.28f, .29f, .33f)
                                  : route_colour (cell.distance));
      for (auto delta : { plan_displacement (-h, -h),
                          plan_displacement (-h, h),
                          plan_displacement (h, h),
                          plan_displacement (h, -h) })
        dl.vertex (s.on_ground (plan (cell.point) + delta, .049f * u::m));
    }
    dl.end ();
    m_routes = dl.empty () ? nullptr : r.create_mesh (dl);
  }

  void Scene::update (Renderer& r, const Survey& s, const Plan& plan) {
    m_turf.changed ();
    m_crop_month = 0;
    DrawList fixed, herbs, flowers;
    m_plants.clear ();
    m_planned_beds.clear ();
    for (auto& bed : m_beds)
      bed.replaced = false;
    unsigned id = 0;
    for (const auto& a : plan.items) {
      if (a.cover ()) {
        using game::lawn::Mix;
        game::lawn::sow (herbs,
                         flowers,
                         { a.kind == Kind::clover ? Mix::clover : Mix::meadow,
                           a.at,
                           a.width,
                           a.depth,
                           a.height,
                           a.angle },
                         [&] (auto at) { return s.level (at); });
      } else if (a.structure ()) {
        if (a.kind != Kind::fence && !m_materials.boards)
          m_materials.load (r, true);
        draw_structure (fixed, s, a, m_materials);
      } else if (auto t = a.tree (s)) {
        DrawList leaves;
        leaves.set_texture (m_leaf_atlas.get ());
        leaves.state ().cull = false;
        leaves.begin (Prim::Triangles);
        bark (fixed, surface_detail (r));
        fixed.begin (Prim::Triangles);
        garden_tree (botanical_models (), *t, id++, fixed, leaves);
        fixed.end ();
        fixed.set_texture (nullptr);
        fixed.plain ();
        leaves.end ();
        add_canopy (r, m_plants, *t, leaves);
      } else {
        draw_planting (fixed, s, a, surface_detail (r));
        if (a.kind == Kind::bed && (!a.existing || a.mulch.present ())) {
          if (a.existing)
            for (auto& old : m_beds)
              if (moppe::plan (old.bed.soil) == a.at)
                old.replaced = true;
          DrawList surface;
          draw_soil (surface, s, a);
          Bed bed { s.on_ground (a.at, a.height), a.width, a.depth, a.angle };
          m_planned_beds.push_back ({ bed, r.create_mesh (surface) });
        }
      }
    }
    auto collect = [&] (const DrawList& dl) {
      return dl.vertices ().empty () ? MeshPtr {} : r.create_mesh (dl);
    };
    fixed.batch_static_materials ();
    m_objects = collect (fixed);
    m_sown = collect (herbs);
    m_sown_flowers = collect (flowers);
  }

  void Scene::vegetation (Renderer& r,
                          const Survey& site,
                          const Plan& plan,
                          const View& view) {
    if (site.local_plot () && view.layer == Layer::terrain &&
        (view.on_foot () ||
         (view.mode == Mode::orbit && view.distance < 30.f * u::m)))
      m_turf.prepare (
        r, site, view.visibility.proposed ? &plan : nullptr, view.target);
    // July is the single mature preview for every supported bed crop.
    const unsigned month =
      view.mature_crops
        ? 7
        : unsigned (std::chrono::year_month_day (view.day).month ());
    if (month == m_crop_month)
      return;
    DrawList plants;
    for (const auto& item : plan.items)
      if (item.kind == Kind::bed && item.crop != Crop::soil)
        draw_crops (plants, site, item, crop_stage (item.crop, month));
    m_crops = plants.empty () ? nullptr : r.create_mesh (plants);
    m_crop_month = month;
  }

  void Scene::draw (Renderer& r,
                    const Survey& s,
                    const Frame& frame,
                    const View& view,
                    const game::SkyReading& sky,
                    const Plan& design,
                    const Inspect& inspect,
                    const Gardener& gardener,
                    const Digger& digger) {
    const bool scan = view.mode == Mode::scan;
    const bool photo =
      view.layer == Layer::aerial || view.layer == Layer::drone;
    const bool wide = view.mode == Mode::district ||
                      (view.distance > 170.f * u::m &&
                       view.mode != Mode::plan && view.mode != Mode::walk);
    const bool hours = view.layer == Layer::sun;
    const bool routes = view.layer == Layer::routes;
    const bool levels = inspect.ruling () && inspect.levels && view.hud;
    const bool today = !scan && !photo;
    const bool person = today && view.mode != Mode::district;
    game::AvatarCustomization style;
    style.gardener = view.gardener;
    const game::figure::ScopedAvatar selected (&style);
    auto actor = gardener.pose ();
    const auto month =
      unsigned (std::chrono::year_month_day (view.day).month ());
    const Palette palette (view.day);
    const bool flowering = month >= 5 && month <= 9 && view.visibility.foliage;
    game::AvatarSkeleton body;
    if (digger.mounted ())
      digger.pose (gardener, view.elapsed, actor, body);
    else if (person) {
      auto local = game::local_walker (actor, actor.position);
      body = game::pose_on_ground (local,
                                   view.elapsed,
                                   false,
                                   &gardener.ground (),
                                   actor.position,
                                   &gardener.obstacles ());
      game::irrigation::pose (body, actor, gardener.water (), s.yard.water);
    }
    auto draw = [&] (const MeshPtr& mesh, DisplayColor tint = unchanged) {
      if (mesh)
        r.draw_mesh_at (*mesh, { Mat4::identity (), {}, {}, tint });
    };
    auto solids = [&] (bool casting) {
      if (view.visibility.buildings) {
        draw (m_facade);
        draw (m_city[0]);
        draw (m_city[1]);
        if (wide && !casting)
          draw (m_city[2]);
      }
      for (const auto& mesh : m_parts)
        draw (mesh);
      for (unsigned i = 0; i < m_door.size (); ++i) {
        if (!m_door[i])
          continue;
        const auto f = game::yard::leaf (s.yard, gardener.yard (), i);
        r.draw_mesh (*m_door[i],
                     game::model_mesh::body_frame (
                       f.at, f.forward, unit_direction (Vec3 (0, 1, 0))));
      }
      if (casting || !view.cutaway) {
        const bool at_door = view.on_foot () && gardener.at_store ();
        for (std::size_t i = 0; i < m_roofs.size (); ++i)
          if (casting || i != 0 || !at_door)
            draw (m_roofs[i]);
      }
      m_water.clear (frame.eye);
      game::irrigation::draw (
        m_water, gardener.water (), s.yard.water, frame.eye, {}, casting);
      digger.draw (r, m_water, casting);
      if (!m_water.empty ())
        r.draw_list (m_water);
      const bool stems =
        casting || !view.hide_trees || !view.visibility.foliage;
      const bool show_crowns =
        casting || (!view.hide_trees && !hours && !routes && !levels);
      const bool crowns = show_crowns && view.visibility.foliage;
      if (crowns && (view.on_foot () || view.mode == Mode::orbit)) {
        if (flowering)
          draw (m_summer, palette.leaves ());
        draw (m_bank_leaves, palette.leaves ());
        if (month == 9 || month == 10)
          draw (m_bank_flowers);
      }
      auto foliage = [&] (const Canopy& tree) {
        if (!casting && view.mode == Mode::garden &&
            between (tree.tree,
                     frame.eye,
                     s.on_ground (plan (actor.position), 1.48f * u::m)))
          return;
        draw (tree.leaves, palette.leaves (tree.tree.kind));
        if (month == 5)
          draw (tree.blossom);
        else if (tree.tree.kind == "berry" ? month == 7 || month == 8
                                           : month == 8 || month == 9)
          draw (tree.fruit);
      };
      if (stems) {
        draw (m_trunks);
        draw (m_far_trunks);
      }
      if (show_crowns)
        for (const auto& t : m_local)
          if (t.tree.evergreen () || crowns)
            foliage (t);
      if (crowns) {
        draw (m_canopy, palette.leaves ());
        draw (m_far_canopy, palette.leaves ());
      }
      if (!casting && !hours && !routes) {
        auto dress = [&] (const Soil& box) {
          draw (box.mesh,
                wet_soil (box.bed, gardener.watering ().on (box.bed)));
        };
        for (const auto& box : m_beds)
          if (!box.replaced || !view.visibility.proposed)
            dress (box);
        if (view.visibility.proposed)
          for (const auto& box : m_planned_beds)
            dress (box);
      }
      if (view.visibility.proposed) {
        draw (m_objects);
        if (!hours)
          draw (m_crops);
        if (!hours && !routes && !levels) {
          draw (m_sown, palette.turf);
          if (flowering)
            draw (m_sown_flowers);
        }
        if (show_crowns)
          for (const auto& t : m_plants)
            if (t.tree.evergreen () || crowns)
              foliage (t);
      }
    };
    if (today && direction_value (sky.sun)[1] > 0) {
      r.begin_shadow_casters ();
      draw (m_land[0]);
      draw (m_land[1]);
      solids (true);
      if (person)
        game::figure::cast_shadow (r, body, actor.position, view.elapsed);
      r.end_shadow_casters ();
      // Keep the side fences in the first cascade across the usable
      // width of the garden. Blending at a wall gives blocky shadows
      // when the sun skims the line of posts.
      auto radius =
        view.on_foot () ? 41.f * u::m
        : view.mode == Mode::plan
          ? 98.f * u::m
          : std::clamp (view.distance * .96f, 60.f * u::m, 710.f * u::m);
      r.render_local_shadow (
        { { cascade (frame.focus, radius, sky.sun),
            cascade (frame.focus,
                     view.on_foot () ? 118.f * u::m : radius * 2,
                     sky.sun) } });
    }
    r.draw_sky ({ view.elapsed,
                  sky.sun_height,
                  .08f * proportion[one],
                  sky.light,
                  sky.horizon });
    if (scan) {
      draw (m_scan);
    } else {
      draw (view.layer == Layer::aerial  ? m_aerial
            : view.layer == Layer::drone ? m_drone
                                         : m_land[0],
            photo ? unchanged : palette.ground);
      draw (m_land[1]);
      if (wide || view.on_foot () || view.mode == Mode::orbit ||
          view.distance > 395.f * u::m) {
        draw (m_land[2]);
        draw (m_land[3]);
      }
      if (today) {
        if (hours)
          draw (m_hours);
        else if (routes)
          draw (m_routes);
        else if (!levels &&
                 (view.on_foot () ||
                  (view.mode == Mode::orbit && view.distance < 94.f * u::m))) {
          if (view.on_foot () || view.distance < 30.f * u::m)
            for (const auto& [_, patch] : m_turf.patches ()) {
              draw (patch.leaves, palette.turf);
              if (flowering)
                draw (patch.flowers);
            }
          draw (m_grass, palette.turf);
          draw (m_herbs, palette.turf);
          if (month == 10)
            draw (m_litter);
          else if (month >= 11 || month < 4)
            draw (m_litter, { .69f, .73f, .85f });
          if (flowering)
            draw (m_blossom);
        }
        solids (false);
        // The seat becomes the pose origin before the walker climbs on.
        // Check the moving head so Eye level starts outside the hat.
        const auto eye =
          moved (actor.position,
                 digger.mounted () ? body.head - position_t {}
                                   : displacement ({}, 1.34f * u::m, {}));
        if (person && (view.mode != Mode::walk || digger.mounted ()) &&
            (eye - frame.eye).magnitude () > .61f * u::m) {
          m_actor.clear ();
          const game::figure::ScopedStream stream (r, 0, view.elapsed);
          game::render_walker (m_actor,
                               actor,
                               view.elapsed,
                               {},
                               game::Outfit::blue_jacket,
                               {},
                               nullptr,
                               {},
                               &body);
          if (!m_actor.empty ())
            r.draw_list (m_actor);
        }
        r.light_opaque_scene ({ .use_terrain = false });
        r.draw_model_glass ();
      }
    }
    if (levels && !scan)
      draw (m_levels[view.on_foot () || view.distance < 58.f * u::m ? 0 : 1]);
    if (scan || (!view.hud && view.mode != Mode::plan))
      return;
    auto& ink = m_ink;
    ink.clear ();
    ink.lit (false);
    ink.fogged (false);
    ink.begin (Prim::Triangles);
    const bool map = view.mode == Mode::plan || view.mode == Mode::district;
    const auto width = view.mode == Mode::walk
                         ? .012f * u::m
                         : std::clamp (view.distance / (map ? 3250.f : 1250.f),
                                       .012f * u::m,
                                       1.4f * u::m);
    if (view.boundary && !view.on_foot () &&
        (map || view.distance > 10.f * u::m)) {
      ink.color (gold);
      for (auto edge : s.parcel.outline ())
        line (ink, s, edge.a, edge.b, width, .145f * u::m);
    }
    if (view.grid) {
      ink.color (.68f, .78f, .62f);
      const int step = view.distance < 90.f * u::m ? 1 : 5;
      const auto [lo, hi] = s.parcel.bounds ();
      const auto floor = [step] (meters_t v) {
        return step * int (std::floor (meters_value (v) / step));
      };
      const auto x0 = floor (x_of (lo)), x1 = -floor (-x_of (hi));
      const auto z0 = floor (z_of (lo)), z1 = -floor (-z_of (hi));
      for (int x = x0; x <= x1; x += step)
        line (ink,
              s,
              plan_position (x, z0),
              plan_position (x, z1),
              .31f * width,
              .09f * u::m);
      for (int z = z0; z <= z1; z += step)
        line (ink,
              s,
              plan_position (x0, z),
              plan_position (x1, z),
              .31f * width,
              .09f * u::m);
    }
    if (view.visibility.proposed)
      for (int i = 0; i < int (design.items.size ()); ++i) {
        const auto& p = design.items[i];
        if (inspect.collector (view, design) == &p) {
          rain_marks (ink, s, design, p, view, width);
          continue;
        }
        if (!map && i != inspect.selected)
          continue;
        ink.color (i == inspect.selected ? gold
                                         : DisplayColor (.49f, .94f, .76f));
        rectangle (ink,
                   s,
                   p,
                   width * .8f,
                   (p.tree (s) || p.cover () ? meters_t {} : p.height) +
                     .09f * u::m);
      }
    if ((view.on_foot () && view.hud) || routes || inspect.preview) {
      const auto radius =
        routes ? std::max (.023f * u::m, width * 1.3f) : .019f * u::m;
      auto ring = [&] (plan_position_t centre, meters_t size) {
        auto point = [&] (int j) {
          float a = j * tau / 44;
          return s.on_ground (centre + plan_displacement (size * std::cos (a),
                                                          size * std::sin (a)),
                              (routes ? .16f : .065f) * u::m);
        };
        auto prev = point (0);
        for (int i = 1; i <= 44; ++i) {
          auto q = point (i);
          tube (ink, prev, q, radius);
          prev = q;
        }
      };
      if (routes && inspect.source) {
        ink.color (DisplayColor (.08f, .23f, .25f));
        if (inspect.trip) {
          const auto& path = inspect.trip->line;
          for (std::size_t i = 1; i < path.size (); ++i)
            line (ink, s, path[i - 1], path[i], radius * 1.8f, .082f * u::m);
          ink.color (DisplayColor (1.f, .98f, .83f));
          for (std::size_t i = 1; i < path.size (); ++i)
            line (ink, s, path[i - 1], path[i], radius, .172f * u::m);
          ring (path.back (), .43f * u::m);
        }
        ink.color (gold);
        ring (*inspect.source, .52f * u::m);
      }
      ink.color (gold);
      if (auto goal = gardener.goal (); goal && view.on_foot () && view.hud) {
        auto a = plan (gardener.feet ());
        for (auto it = gardener.route ().rbegin ();
             it != gardener.route ().rend ();
             ++it) {
          const auto d = plan (*it) - a;
          const auto n = int (meters_value (length (d)) / .37f);
          for (int i = 0; i < n; ++i)
            line (ink,
                  s,
                  a + d * ((i + .36f) / n),
                  a + d * ((i + .75f) / n),
                  radius,
                  .052f * u::m);
          a = plan (*it);
        }
        ring (plan (*goal), .23f * u::m);
      }
      if (inspect.menu && inspect.at)
        ring (*inspect.at, .23f * u::m);
      if (!map && (inspect.preview || gardener.pending ())) {
        const auto& p =
          inspect.preview ? *inspect.preview : *gardener.pending ();
        // Only draw the proposed envelope. Neither the saved mesh nor
        // the shade and walk indices need rebuilding during a drag.
        auto safe = [&] (float x, float z) {
          return s.ground.back ().sample (p.point (x, z)).has_value ();
        };
        if (safe (-.5f, -.5f) && safe (-.5f, .5f) && safe (.5f, -.5f) &&
            safe (.5f, .5f)) {
          ink.color (inspect.conflict.empty ()
                       ? DisplayColor (.54f, 1.f, .77f)
                       : DisplayColor (1.f, .28f, .13f));
          auto pen = std::max (radius, width * 1.35f);
          const auto lift = .13f * u::m;
          if (p.round ())
            ring (p.at, .5f * p.width);
          else {
            rectangle (ink, s, p, pen, lift);
            if (!map && p.height > lift) {
              rectangle (ink, s, p, pen * .7f, p.height);
              for (float x : { -.5f, .5f })
                for (float z : { -.5f, .5f }) {
                  auto at = p.point (x, z);
                  tube (ink,
                        s.on_ground (at, lift),
                        s.on_ground (at, p.height),
                        pen * .7f);
                }
            }
          }
          if (inspect.selected)
            line (ink,
                  s,
                  design.items[*inspect.selected].at,
                  p.at,
                  pen * .55f,
                  lift);
          if (!map)
            tube (ink,
                  s.on_ground (p.at),
                  s.on_ground (p.at, p.height),
                  pen * .75f);
        }
      }
    }
    if (inspect.at) {
      const auto p = *inspect.at;
      ink.color (gold);
      if (inspect.start) {
        const auto start = *inspect.start;
        const auto stroke = std::min (width, .13f * u::m);
        ink.color (.06f, .19f, .17f);
        line (ink, s, start, p, stroke * 1.65f, .14f * u::m);
        ink.color (.99f, .96f, .80f);
        line (ink, s, start, p, stroke, .205f * u::m);
        ink.color (gold);
        tube (
          ink, s.on_ground (start), s.on_ground (start, .83f * u::m), stroke);
        if (auto q = inspect.section_point ()) {
          ink.color (.99f, .96f, .80f);
          tube (ink, s.on_ground (*q), s.on_ground (*q, .65f * u::m), stroke);
        }
        ink.color (.45f, .86f, 1.f);
      }
      if ((inspect.pinned || inspect.measuring || inspect.placing) &&
          !inspect.menu && !inspect.selected)
        tube (ink, s.on_ground (p), s.on_ground (p, .83f * u::m), width);
    }
    ink.end ();
    if (!ink.vertices ().empty ())
      r.draw_list (ink);
  }
}
