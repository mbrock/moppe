#include "tree_mesh.hh"

#include "orchard.hh"

#include <moppe/gfx/signal.hh>
#include <moppe/render/foliage_atlas.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/render/tree_archetypes.hh>
#include <moppe/render/tube.hh>

#include <cmath>

namespace moppe::garden {
  using namespace render;

  namespace {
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

    const Texture* foliage_texture (Renderer& r) {
      static constexpr int key = 0;
      return r.cached_texture (&key, leaf_atlas);
    }

    // An editable tree must keep its form if a neighbour is removed.
    // Quantise the base to keep harmless coordinate rounding invisible.
    unsigned variant_at (const Tree& t) {
      auto cell = [] (meters_t v) {
        return std::uint32_t (std::lround (meters_value (v) * 16.f));
      };
      return lattice_hash (cell (x_of (t.foot)), cell (z_of (t.foot)), 19237u) &
             4095u;
    }

    void bark (DrawList& dl, const Texture* materials) {
      dl.material (0.f, .84f, 0.f);
      if (materials) {
        dl.set_texture (materials);
        dl.surface_detail (SurfaceDetail::Wood);
      }
    }

    // Only interpret unlabelled woodland envelopes, never a garden tree.
    // Mix low-skirted spruce under the high pine crowns. Broad groups and
    // scrub are poor evidence for a single conifer; leave them deciduous.
    Tree woodland_form (const Tree& t, unsigned number) {
      if (t.kind != "canopy" || t.height < 6.f * u::m ||
          t.east_radius + t.north_radius > t.height * .66f ||
          (number >> 2) % 5 >= 2)
        return t;
      auto form = t;
      form.kind = t.height < 14.f * u::m || (number & 256u) ? "spruce" : "pine";
      return form;
    }

    // Every tree has a measured or annotated foot. Scale the game's
    // botanical models to each stem and its two measured crown radii.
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
                     : t.kind == "pine"   ? ForestSpecies::Pine
                     : t.kind == "spruce" ? ForestSpecies::Conifer
                     : t.kind == "fruit"  ? ForestSpecies::Apple
                     : t.kind == "plum" || t.kind == "berry"
                       ? ForestSpecies::FellBirch
                       : ForestSpecies::Broadleaf;
      const auto variant = number % lib.variants;
      const auto slice = lib.slice_for (species, variant, tier);
      // Keep the middle tier's woody forks visible in winter. For foliage
      // use Moppe's two-sided folded sprays, not the solid ellipsoids.
      const auto index = std::size_t (species) * lib.variants + variant;
      const auto crown = tier == 2   ? slice
                         : tier == 1 ? lib.boughs[index]
                                     : lib.crowns[index];
      const auto profile = tree_species_profile (species);
      const auto crown_base = profile.crown_base_ratio.numerical_value_in (one);
      const auto base = position_value (t.foot);
      const float sin_a = std::sin (number * 2.4f);
      const float cos_a = std::cos (number * 2.4f);
      const auto bark = t.kind == "birch"  ? DisplayColor (.76f, .74f, .68f)
                        : t.kind == "pine" ? DisplayColor (.48f, .32f, .22f)
                                           : DisplayColor (.32f, .23f, .16f);
      const auto thicket =
        mix_display ({ .23f, .34f, .17f },
                     { .39f, .46f, .22f },
                     (.5f + .5f * sin_a) * blend_weight[one]);
      const auto green = t.kind == "oak"     ? DisplayColor (.28f, .39f, .14f)
                         : brush             ? thicket
                         : t.kind == "pine"  ? DisplayColor (.26f, .37f, .27f)
                         : t.evergreen ()    ? DisplayColor (.23f, .33f, .31f)
                         : round             ? DisplayColor (.29f, .39f, .16f)
                         : t.kind == "plum"  ? DisplayColor (.25f, .40f, .19f)
                         : t.kind == "maple" ? DisplayColor (.32f, .465f, .16f)
                         : t.kind == "berry" ? DisplayColor (.25f, .48f, .23f)
                         : t.kind == "fruit" ? DisplayColor (.325f, .54f, .19f)
                                             : DisplayColor (.31f, .44f, .19f);
      auto record = [&] (DrawList& dl, bool leaf) {
        const auto color = leaf ? green : bark;
        const auto mesh = leaf ? crown : slice;
        const auto first = leaf ? mesh.wood_index_count : 0u;
        const auto end = leaf ? mesh.index_count : mesh.wood_index_count;
        for (auto k = first; k < end; ++k) {
          const auto& v = lib.vertices[lib.indices[mesh.first_index + k]];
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
          float c = .24f + .76f * n[3];
          if (leaf) {
            // Light reaches the leader and the outer tips first. Keep
            // the spray's own occlusion and tint through both folds.
            const auto rise =
              std::clamp ((pos[1] - crown_base) / (1.f - crown_base), 0.f, 1.f);
            const auto edge = std::min (1.f, pos[0] * pos[0] + pos[2] * pos[2]);
            c = (.44f + .56f * n[3]) * (.95f + .41f * (pos[3] - 1.f)) *
                (.72f + .35f * rise + .12f * edge + .07f * cos_a);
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
      record (wood, false);
      record (leaves, true);
    }

    void far_tree (const Tree& t, DrawList& wood, DrawList& leaves) {
      const auto base = t.foot;
      wood.color (.34f, .25f, .18f);
      render::tube (wood,
                    base,
                    at_height (plan (base), y_of (base) + t.height * .6f),
                    t.trunk_radius,
                    6);
      const auto rad =
        Vec3 (meters_value (t.east_radius),
              meters_value (t.height) * (t.kind == "pine" ? .22f : .32f),
              meters_value (t.north_radius));
      const auto y =
        t.evergreen () ? meters_value (t.height) - rad[1] : rad[1] * 2.12f;
      const auto centre = position_value (base) + Vec3 (0, y, 0);
      const float light = .78f + .17f * std::sin (centre[0] + centre[2]);
      if (t.evergreen ())
        leaves.color (.225f * light, .335f * light, .25f * light);
      else
        leaves.color (.32f * light, .445f * light, .22f * light);
      leaves.push ();
      leaves.translate (centre);
      leaves.scale (rad);
      leaves.sphere (1.f, 6, 4);
      leaves.pop ();
    }

    Canopy grow (Renderer& r,
                 const Tree& t,
                 unsigned number,
                 DrawList& wood,
                 const Texture* atlas) {
      DrawList leaves, blossom, fruit;
      leaves.set_texture (atlas);
      leaves.state ().cull = false;
      leaves.begin (Prim::Triangles);
      garden_tree (botanical_models (), t, number, wood, leaves);
      leaves.end ();
      draw_orchard (blossom, fruit, t, leaves);
      return { t,
               r.create_mesh (leaves),
               blossom.empty () ? nullptr : r.create_mesh (blossom),
               fruit.empty () ? nullptr : r.create_mesh (fruit) };
    }
  }

  Canopy plant_tree (Renderer& r, const Tree& t, DrawList& wood) {
    bark (wood, surface_detail (r));
    wood.begin (Prim::Triangles);
    auto canopy = grow (r, t, variant_at (t), wood, foliage_texture (r));
    wood.end ();
    return canopy;
  }

  void TreeMeshes::load (Renderer& r, const Survey& s) {
    if (s.trees.empty ())
      return;
    auto* atlas = foliage_texture (r);
    const auto& lib = botanical_models ();
    DrawList wood, leaves, evergreens;
    bark (wood, surface_detail (r));
    for (auto list : { &leaves, &evergreens }) {
      list->set_texture (atlas);
      list->state ().cull = false;
      list->begin (Prim::Triangles);
    }
    wood.begin (Prim::Triangles);
    unsigned i = 0;
    constexpr auto street_radius = 137.f * u::m;
    constexpr auto blocks_radius = 236.f * u::m;
    const auto centre =
      s.source.kalna ? plan_position (0, 0) : s.parcel.bounds ().centre ();
    auto distance = [centre] (const Tree& t) {
      return length (plan (t.foot) - centre);
    };
    auto single = [&] (const Tree& t) {
      return t.local || (s.source.kalna && t.evergreen ());
    };
    auto stand = [&] (const Tree& t, unsigned tier) {
      const auto number = s.source.kalna ? i++ : variant_at (t);
      const auto form = s.source.kalna ? t : woodland_form (t, number);
      auto& foliage = form.evergreen () ? evergreens : leaves;
      garden_tree (lib, form, number, wood, foliage, tier);
    };
    for (const auto& t : s.trees) {
      if (single (t)) {
        auto number = !s.source.kalna ? variant_at (t) : i++;
        local.push_back (grow (r, t, number, wood, atlas));
      } else if (distance (t) < street_radius)
        stand (t, 2);
    }
    for (auto list : { &leaves, &evergreens }) {
      list->end ();
      list->set_texture (nullptr);
      list->begin (Prim::Triangles);
    }
    for (const auto& t : s.trees) {
      const auto dist = distance (t);
      if (!single (t) && dist >= street_radius && dist < blocks_radius)
        stand (t, 1);
    }
    wood.end ();
    leaves.end ();
    evergreens.end ();
    if (!wood.empty ())
      trunks = r.create_mesh (wood);
    if (!leaves.empty ())
      canopy = r.create_mesh (leaves);
    wood.clear ();
    leaves.clear ();
    if (s.source.kalna) {
      // The city survey's distant crowns represent whole tree groups.
      wood.begin (Prim::Triangles);
      for (const auto& t : s.trees)
        if (!single (t) && distance (t) >= blocks_radius)
          far_tree (t, wood, leaves);
      wood.end ();
    } else {
      // Reduced crowns retain the folded boughs' side and top profiles.
      leaves.state ().cull = false;
      for (auto list : { &wood, &leaves, &evergreens })
        list->begin (Prim::Triangles);
      for (const auto& t : s.trees)
        if (!single (t) && distance (t) >= blocks_radius)
          stand (t, 0);
      for (auto list : { &wood, &leaves, &evergreens })
        list->end ();
    }
    if (!wood.empty ())
      far_trunks = r.create_mesh (wood);
    if (!leaves.empty ())
      far_canopy = r.create_mesh (leaves);
    if (!evergreens.empty ())
      needles = r.create_mesh (evergreens);
  }

}
