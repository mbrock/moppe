#include "scene.hh"

#include "christmas.hh"
#include "digger.hh"
#include "levels.hh"
#include "orchard.hh"
#include "person.hh"
#include "planting.hh"
#include "plot.hh"
#include "soil.hh"
#include "structures.hh"
#include "yard.hh"

#include <moppe/render/shared_texture.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/lawn.hh>
#include <moppe/shared/model_mesh.hh>

#include <cmath>
#include <map>
#include <numbers>
#include <random>
#include <stdexcept>

namespace moppe::garden {
  using namespace render;

  namespace {
    constexpr float tau = std::numbers::pi_v<float> * 2;
    constexpr auto gold = DisplayColor (.98f, .76f, .25f);
    constexpr DisplayColor unchanged (1.f, 1.f, 1.f);

    // A repeating field fixed to the ground, not the camera. Leave the
    // house dry even when its roof and front wall are cut away.
    void snowfall (DrawList& dl,
                   const Frame& frame,
                   const Platform& floor,
                   seconds_t now,
                   bool inside) {
      dl.clear ();
      dl.lit (false);
      dl.begin (Prim::Triangles);
      std::minstd_rand random (2412);
      auto roll = [&] { return float (random ()) / float (random.max ()); };
      const auto centre = plan_value (plan (frame.focus));
      const auto t = seconds_value (now);
      const auto depth =
        dot (position_value (frame.focus) - position_value (frame.eye),
             frame.forward);
      for (int i = 0; i < 3200; ++i) {
        const auto phase = tau * roll ();
        const auto drift = .42f * std::sin (phase + t * .8f);
        const auto x =
          centre.x () +
          std::remainder (32 * roll () + drift - centre.x (), 32.f);
        const auto z =
          centre.z () +
          std::remainder (32 * roll () + .5f * drift - centre.z (), 32.f);
        const auto start = 12.f * roll ();
        const auto y =
          10.f - std::fmod (start + t * (.63f + .54f * roll ()), 12.f);
        const auto size = (.012f + .028f * roll ()) * u::m;
        const auto base = inside ? floor.top : y_of (frame.focus) - 1.1f * u::m;
        const auto p = at_height (plan_position (x, z), base + y * u::m);
        const auto d =
          dot (position_value (p) - position_value (frame.eye), frame.forward);
        if (d < (inside ? depth : 2.5f) || floor.area.contains (plan (p)))
          continue;
        const auto a = frame.right * meters_value (size);
        const auto b = frame.up * meters_value (size);
        const auto q = position_value (p);
        dl.color (1.f, 1.f, 1.f);
        for (auto v : { q + a, q + b, q - a, q - a, q - b, q + a })
          dl.vertex (v);
      }
      dl.end ();
    }

    struct PictureKey {
      std::weak_ptr<const Photo> source;
      bool operator== (const PictureKey& other) const {
        return !source.owner_before (other.source) &&
               !other.source.owner_before (source);
      }
    };

    TexturePtr photograph (Renderer& r, const Photo& photo) {
      return r.create_texture ({ photo.width,
                                 photo.height,
                                 TextureFormat::RGB8,
                                 TextureFilter::Mipmap,
                                 TextureWrap::Clamp,
                                 4.f },
                               photo.rgb.data ());
    }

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
        if (kind == "spruce" || kind == "pine")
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

    void tube (DrawList& list, position_t a, position_t b, meters_t radius) {
      if (length2 (position_value (a) - position_value (b)) > 1e-8f)
        render::tube (list, a, b, radius, 6);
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

  void Scene::load (Renderer& r,
                    const Survey& s,
                    const Shade& shade,
                    std::span<YardPart> parts) {
    const auto dir = s.assets ();
    if (!s.directory.empty () && fs::exists (s.directory / "jul.mesh"))
      m_winter = r.create_indexed_mesh (read_mesh (s.directory / "jul.mesh"));
    std::map<std::string, const Texture*> loaded;
    auto image = [&] (const std::string& name) {
      auto& texture = loaded[name];
      if (!texture) {
        m_images.push_back (photograph (r, read_photo (dir / (name + ".rgb"))));
        texture = m_images.back ().get ();
      }
      return texture;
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
    const Texture* tile = nullptr;
    auto land = [&] (std::size_t i,
                     const std::string& texture,
                     bool photo = false) {
      if (s.source.kalna)
        return mesh (s.source.grids[i], texture, photo);
      if (!texture.empty () && fs::exists (dir / (texture + ".rgb")))
        return r.create_indexed_mesh (plot_land (
          s, image (texture), i, photo ? LandCover::photo : LandCover::mapped));
      if (!tile) {
        m_images.push_back (lawn_tile (r));
        tile = m_images.back ().get ();
      }
      return r.create_indexed_mesh (plot_land (s, tile, i));
    };
    if (s.planar ())
      m_land[0] = land (0, "");
    else {
      for (std::size_t i = 0; i < s.source.grids.size (); ++i) {
        const auto& name = s.source.grids[i];
        m_land[i] =
          land (i, !i && fs::exists (dir / "lawn.rgb") ? "lawn" : name);
      }
      if (fs::exists (dir / "grass.mesh"))
        m_grass = mesh ("grass");
      if (fs::exists (dir / "bank-leaves.mesh"))
        m_bank_leaves = mesh ("bank-leaves");
      if (fs::exists (dir / "bank-flowers.mesh"))
        m_bank_flowers = mesh ("bank-flowers");
      if (s.source.kalna || fs::exists (dir / "street.mesh"))
        m_city[0] =
          mesh ("street", fs::exists (dir / "street.rgb") ? "street" : "");
      if (s.source.kalna || fs::exists (dir / "district.mesh"))
        m_city[1] = mesh ("district");
      if (s.source.kalna || fs::exists (dir / "skyline.mesh"))
        m_city[2] = mesh ("skyline");
      if (fs::exists (dir / "facade.mesh"))
        m_facade = mesh ("facade", "facade");
      if (s.source.aerial)
        m_aerial = land (0, "aerial", true);
      if (s.source.drone)
        m_drone = land (0, "drone", true);
      if (!s.scan_date.empty ())
        m_scan = mesh ("scan", "scan", true);
    }
    if (!s.buildings.empty () || !s.hardscape.empty ())
      m_materials.load (r, true);
    if (s.has_structures ())
      m_fixed = r.create_indexed_mesh (fixed_structures (s, m_materials));
    m_trees.load (r, s);
    auto room = [&] (const std::string& name) -> MeshPtr {
      if (!fs::exists (dir / (name + ".mesh")))
        return {};
      return mesh (name, s.source.atlas);
    };
    m_inside = room ("inside");
    m_loft = room ("loft");
    m_loft_inside = room ("loft-inside");
    for (const auto& door : s.interior.doors)
      m_leaves.push_back (
        mesh (door.model (int (m_leaves.size ())), s.source.atlas));
    const auto* detail =
      s.source.atlas.empty () ? nullptr : image (s.source.atlas);
    if (detail && fs::exists (dir / "places-summer.mesh")) {
      auto herbs = read_mesh (dir / "places-summer.mesh");
      herbs.runs.front ().texture = detail;
      m_summer = r.create_indexed_mesh (herbs);
    }
    for (auto& part : parts) {
      if (part.textured)
        part.mesh.runs.front ().texture = detail;
      if (part.leaf >= 0) {
        m_door[part.leaf] = r.create_indexed_mesh (part.mesh);
        continue;
      }
      auto& group = part.roof ? m_roofs : m_parts;
      group.push_back (r.create_indexed_mesh (part.mesh));
    }
    for (const auto& bed : shade.beds ()) {
      DrawList surface;
      draw_soil (surface, s, Proposal::measured (s, bed));
      m_beds.push_back ({ bed, r.create_mesh (surface) });
    }
    if (s.source.kalna) {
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
    m_hours = StudyLayer::heat (r, s, map);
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

  void Scene::access (Renderer& r,
                      const Survey& s,
                      const Access& paths,
                      std::optional<meters_t> reach) {
    m_routes = StudyLayer::access (r, s, paths, reach);
  }

  void Scene::build (Item& out, Renderer& r, const Survey& s) {
    const auto& a = out.model;
    auto collect = [&] (const DrawList& dl) {
      return dl.empty () ? MeshPtr {} : r.create_mesh (dl);
    };
    DrawList fixed;
    if (a.cover ()) {
      DrawList herbs, flowers;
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
      out.sown = collect (herbs);
      out.flowers = collect (flowers);
      return;
    }
    if (a.structure ()) {
      if (a.kind != Kind::fence && !m_materials.boards)
        m_materials.load (r, true);
      draw_structure (fixed, s, a, m_materials);
    } else if (auto t = a.tree (s)) {
      out.canopy = plant_tree (r, *t, fixed);
    } else {
      draw_planting (fixed, s, a, surface_detail (r));
      if (a.kind == Kind::bed && (!a.existing || a.mulch.present ())) {
        DrawList surface;
        draw_soil (surface, s, a);
        out.soil.emplace (a.bed (s), r.create_mesh (surface));
      }
    }
    fixed.batch_static_materials ();
    out.solid = collect (fixed);
  }

  void Scene::update (Renderer& r, const Survey& s, const Plan& plan) {
    m_turf.changed ();
    m_crop_month = 0;
    for (auto& bed : m_beds)
      bed.replaced = false;
    // Keep live handles through insertions, deletions and layout swaps.
    // A location can carry more than one object, such as a patio and a
    // bench. Compare the complete model before reusing a handle.
    auto old = std::move (m_items);
    m_items.clear ();
    m_items.reserve (plan.items.size ());
    using Key = std::pair<meters_t, meters_t>;
    auto key = [] (const Proposal& p) {
      return Key { x_of (p.at), z_of (p.at) };
    };
    std::multimap<Key, Item*> previous;
    for (auto& item : old)
      previous.emplace (key (item.model), &item);
    for (const auto& p : plan.items) {
      auto& item = m_items.emplace_back ();
      item.model = p;
      item.model.label.clear ();
      auto [it, last] = previous.equal_range (key (p));
      while (it != last && it->second->model != item.model)
        ++it;
      if (it != last) {
        item = std::move (*it->second);
        previous.erase (it);
      } else {
        build (item, r, s);
      }
      if (p.existing && item.soil)
        for (auto& box : m_beds)
          if (moppe::plan (box.bed.soil) == p.at)
            box.replaced = true;
    }
  }

  void Scene::vegetation (Renderer& r,
                          const Survey& site,
                          const Plan& plan,
                          const View& view,
                          const Gardener* live) {
    const auto season = Season (view.day, site.latitude).month ();
    if (!site.source.kalna && !m_grass && view.layer == Layer::terrain &&
        (view.on_foot () ||
         (view.mode == Mode::orbit && view.distance < 30.f * u::m)))
      m_turf.prepare (r,
                      site,
                      view.visibility.proposed ? &plan : nullptr,
                      view.target,
                      view.snow (season));
    // Per-crop stages use the same local season as the trees.
    const auto month = view.mature_crops ? 7u : season;
    if (!live && month == m_crop_month)
      return;
    for (auto& item : m_items) {
      const auto& p = item.model;
      if (p.kind != Kind::bed || p.crop == Crop::soil)
        continue;
      auto stage = crop_stage (p.crop, month);
      if (auto bed = live ? live->planting (p.at) : nullptr)
        stage = bed->care () == Care::harvest       ? Stage::ripe
                : bed->ripe < .5f * proportion[one] ? Stage::seedling
                                                    : Stage::flowering;
      if (item.stage != stage) {
        DrawList plants;
        draw_crops (plants, site, p, stage);
        item.crops = plants.empty () ? nullptr : r.create_mesh (plants);
        item.stage = stage;
      }
    }
    m_crop_month = live ? 0 : month;
  }

  void
  Scene::draw_reference (Renderer& r, const Survey& s, const Reference& ref) {
    if (!ref.picture)
      return;
    if (m_last_picture.lock () != ref.picture) {
      m_drape.reset ();
      m_registration.reset ();
      m_reference = shared_texture (r, PictureKey { ref.picture }, [&] {
        return photograph (r, *ref.picture);
      });
      m_last_picture = ref.picture;
    }
    if (!s.planar ()) {
      const auto area = ref.area ();
      if (m_registration != area || ref.ink != m_ink_level) {
        auto mesh = drape_picture (s, area, ref.ink, m_reference.get ());
        m_drape =
          mesh.indices.empty () ? nullptr : r.create_indexed_mesh (mesh);
        m_registration = area;
        m_ink_level = ref.ink;
      }
      if (m_drape)
        r.draw_mesh (*m_drape, Mat4::identity ());
      return;
    }
    const auto& ground = s.ground.front ();
    auto normal = ground.plane_normal ();
    const auto y = ground.samples.front () * u::m + .008f * u::m;
    // Depth test against the buildings, beds and trees already drawn.
    // The picture writes no depth and never enters a sun or access study.
    DrawState state;
    state.blend = true;
    state.cull = state.depth_write = false;
    auto& dl = m_ink;
    dl.clear ();
    dl.state (state);
    dl.set_texture (m_reference.get ());
    dl.lit (false);
    dl.fogged (false);
    dl.color (unchanged, ref.ink.numerical_value_in (one));
    dl.begin (Prim::Quads);
    auto corners = ref.area ().corners ();
    for (int i = 0; i < 4; ++i) {
      auto q = corners[i];
      dl.uv (i == 1 || i == 2, i >= 2);
      dl.vertex (at_height (q, y + plane_rise (normal, q - ground.first)));
    }
    dl.end ();
    r.draw_list (dl);
  }

  void Scene::draw (Renderer& r,
                    const Survey& s,
                    const Frame& frame,
                    const View& view,
                    const game::SkyReading& sky,
                    const Plan& design,
                    const Inspect& inspect,
                    const Gardener& gardener,
                    const Digger& digger,
                    Christmas* christmas) {
    const bool scan = view.mode == Mode::scan;
    const bool photo =
      view.layer == Layer::aerial || view.layer == Layer::drone;
    const bool wide = view.mode == Mode::district ||
                      (view.distance > 170.f * u::m &&
                       view.mode != Mode::plan && view.mode != Mode::walk);
    const bool hours = view.layer == Layer::sun;
    const bool routes = view.routes ();
    const bool levels = inspect.ruling () && inspect.levels && view.hud;
    if (m_reference && m_last_picture.expired ()) {
      m_drape.reset ();
      m_registration.reset ();
      m_reference.reset ();
    }
    const auto& tracing = inspect.tracing;
    const bool today = !scan && !photo && !(tracing && tracing->on_image ());
    const bool person = today && !view.riding && view.mode != Mode::district &&
                        !(christmas && christmas->playing);
    const game::figure::ScopedAvatar selected (&looks[view.avatar].style);
    const auto stature = digger.mounted () ? 1.f * scale_factor[one]
                                           : looks[view.avatar].style.scale ();
    auto actor = gardener.pose ();
    const Season season (view.day, s.latitude);
    const auto month = season.month ();
    const Palette palette (season.phase);
    const bool flowering = month >= 5 && month <= 9 && view.visibility.foliage;
    game::AvatarSkeleton body;
    if (digger.mounted ())
      digger.pose (gardener, view.elapsed, actor, body);
    else if (person) {
      auto local = game::local_walker (actor, actor.position);
      body = game::pose_on_ground (
        local,
        view.elapsed,
        false,
        &gardener.ground (),
        actor.position,
        gardener.climbing () ? nullptr : &gardener.obstacles (),
        {},
        stature);
      game::irrigation::pose (
        body, actor, gardener.water (), gardener.supply (), {}, stature);
    }
    auto draw = [&] (const MeshPtr& mesh, DisplayColor tint = unchanged) {
      if (mesh)
        r.draw_mesh_at (*mesh, { Mat4::identity (), {}, {}, tint });
    };
    auto solids = [&] (bool casting) {
      if (view.visibility.buildings) {
        draw (m_fixed);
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
      for (int i = 0; i < int (m_leaves.size ()); ++i)
        for (int panel = 0; panel < s.interior.doors[i].count; ++panel) {
          const auto f = gardener.leaf (i, panel);
          r.draw_mesh (*m_leaves[i],
                       game::model_mesh::body_frame (
                         f.at, f.forward, unit_direction (Vec3 (0, 1, 0))));
        }
      // Only remove the walls above the cut plane. The sun sees the
      // complete house, and the eye-level camera keeps real ceilings.
      const bool reveal =
        !view.riding && !(christmas && christmas->playing) &&
        (view.cutaway || (view.mode == Mode::garden && gardener.cutaway ()));
      if (casting || !reveal || (view.on_foot () && gardener.show_loft ())) {
        draw (m_inside);
        draw (m_loft);
      }
      if (casting || !reveal) {
        draw (m_loft_inside);
        const bool at_door = view.on_foot () && gardener.at_store ();
        for (std::size_t i = 0; i < m_roofs.size (); ++i)
          if (casting || i != 0 || !at_door)
            draw (m_roofs[i]);
      }
      m_water.clear (frame.eye);
      game::irrigation::draw (
        m_water, gardener.water (), gardener.supply (), frame.eye, {}, casting);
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
        draw (m_trees.trunks);
        draw (m_trees.far_trunks);
      }
      if (show_crowns) {
        draw (m_trees.needles);
        for (const auto& t : m_trees.local)
          if (t.tree.evergreen () || crowns)
            foliage (t);
      }
      if (crowns) {
        draw (m_trees.canopy, palette.leaves ());
        draw (m_trees.far_canopy, palette.leaves ());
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
          for (const auto& item : m_items)
            if (item.soil)
              dress (*item.soil);
      }
      if (view.visibility.proposed) {
        for (const auto& item : m_items)
          draw (item.solid);
        if (!hours)
          for (const auto& item : m_items)
            draw (item.crops);
        if (!hours && !routes && !levels)
          for (const auto& item : m_items) {
            draw (item.sown, palette.turf);
            if (flowering)
              draw (item.flowers);
          }
        if (show_crowns)
          for (const auto& item : m_items)
            if (item.canopy && (item.canopy->tree.evergreen () || crowns))
              foliage (*item.canopy);
      }
    };
    const bool daylight = direction_value (sky.sun)[1] > 0;
    // Mesh queries for indoor lamps need nearby casters even after sunset.
    if (today && (daylight || view.cinematic)) {
      r.begin_shadow_casters ();
      draw (m_land[0]);
      draw (m_land[1]);
      solids (true);
      if (person)
        game::figure::cast_shadow (
          r,
          body,
          actor.position,
          view.elapsed,
          Mat4::scaling (Vec3 (1, 1, 1) * stature.numerical_value_in (one)));
      r.end_shadow_casters ();
    }
    if (today && daylight) {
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
      const bool snow = today && view.snow (month);
      if (snow) {
        for (std::size_t i = 0; i < s.ground.size (); ++i) {
          if (!m_snow[i])
            m_snow[i] = r.create_indexed_mesh (
              plot_land (s, nullptr, i, LandCover::mapped));
          draw (m_snow[i], { .84f, .91f, 1.f });
        }
      } else {
        draw (view.layer == Layer::aerial  ? m_aerial
              : view.layer == Layer::drone ? m_drone
                                           : m_land[0],
              photo ? unchanged : palette.ground);
        draw (m_land[1]);
        if (!s.source.kalna || wide || view.on_foot () ||
            view.mode == Mode::orbit || view.distance > 395.f * u::m) {
          draw (m_land[2]);
          draw (m_land[3]);
        }
      }
      if (today) {
        if (snow && m_winter)
          draw (m_winter);
        if (hours) {
          draw (m_hours.ground);
          draw (m_hours.soil);
        } else if (routes)
          draw (m_routes.ground);
        else if (!levels &&
                 (view.on_foot () ||
                  (view.mode == Mode::orbit && view.distance < 94.f * u::m))) {
          if (view.on_foot () || view.distance < 30.f * u::m)
            for (const auto& [_, patch] : m_turf.patches ()) {
              draw (patch.leaves, snow ? unchanged : palette.turf);
              if (flowering)
                draw (patch.flowers);
            }
          if (!snow) {
            draw (m_grass, palette.turf);
            draw (m_herbs, palette.turf);
            if (month == 10)
              draw (m_litter);
            else if (month >= 11 || month < 4)
              draw (m_litter, { .69f, .73f, .85f });
            if (flowering)
              draw (m_blossom);
          }
        }
        solids (false);
        if (christmas && view.outings)
          for (int i = 0; i < 3; ++i) {
            const auto& ride = christmas->rides[i];
            const auto at = s.on_ground (ride.at);
            const bool mounted =
              view.riding == Ride (i) && christmas->chassis.has_value ();
            if ((at - frame.eye).magnitude () < 130.f * u::m)
              draw_ride (
                r,
                m_actor,
                Ride (i),
                mounted
                  ? *christmas->chassis
                  : game::SiteFrame { at, spatial::bearing (ride.heading) },
                mounted ? christmas->roof : unit_direction ({ 0, 1, 0 }),
                mounted ? christmas->gear : RunningGear {},
                ride.travel,
                ride.speed,
                view.elapsed,
                view.riding == Ride (i) ? std::optional (view.avatar)
                                        : std::nullopt);
          }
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
          m_actor.push ();
          m_actor.translate (actor.position);
          m_actor.scale (stature);
          game::figure::draw (m_actor, body, game::Outfit::blue_jacket);
          if (christmas &&
              looks[view.avatar].style.portrait == game::Portrait::Marcel)
            christmas->wear_hat (m_actor, body, actor.position, view.elapsed);
          m_actor.pop ();
          if (!m_actor.empty ())
            r.draw_list (m_actor);
        }
        if (christmas &&
            (frame.eye - christmas->lounge.at).magnitude () < 25.f * u::m)
          christmas->draw (r, m_actor, view);
        OpaqueLighting light { .use_terrain = false };
        if (s.interior.floor && view.visibility.buildings &&
            view.landscape ()) {
          const auto& floor = *s.interior.floor;
          const auto base =
            game::SiteFrame::at_height (floor.area.frame, floor.top);
          light.footings[light.footing_count++] = { base.at - frame.eye,
                                                    base.forward,
                                                    floor.area.width / 2,
                                                    floor.area.depth / 2,
                                                    .85f * proportion[one] };
        }
        r.light_opaque_scene (light);
        r.draw_model_glass ();
        if (snow && christmas) {
          snowfall (m_actor,
                    frame,
                    *s.interior.floor,
                    view.elapsed,
                    !view.riding && gardener.indoors ());
          r.draw_list (m_actor);
        }
      }
    }
    if (view.mode == Mode::plan && view.layer == Layer::terrain &&
        !view.water && !levels) {
      if (tracing) {
        if (!tracing->matching () || tracing->on_image ())
          draw_reference (r, s, tracing->draft);
      } else if (view.show_reference && view.reference)
        draw_reference (r, s, *view.reference);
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
          auto spot = centre + plan_displacement (size * std::cos (a),
                                                  size * std::sin (a));
          if (!routes && view.on_foot ())
            return at_height (spot,
                              gardener.ground ().height (spot) + .065f * u::m);
          return s.on_ground (spot, .16f * u::m);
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
      else if (view.on_foot () && view.hud && !routes && inspect.at &&
               !inspect.pinned && !inspect.preview) {
        ink.color (DisplayColor (.94f, .97f, .85f));
        ring (*inspect.at, .18f * u::m);
      }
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
