#include <moppe/color.hh>
#ifndef __EMSCRIPTEN__
#include <moppe/parallel.hh>
#include <moppe/startup_batch.hh>
#endif
#include <moppe/gfx/mat4.hh>
#include <moppe/platform/platform.hh>
#include <moppe/shared/model_bundle.hh>
#include <moppe/shared/model_mesh.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace moppe::game::model_mesh {
  namespace {
    struct LoadedModel {
      VertexBundle vertices;
      TriangleBundle triangles;
      PaintBundle paints;
      std::optional<FilmBundle> film;
      Mesh primary {};
      render::IndexedMesh packed;
    };

    template <typename BundleType>
    BundleType read_model_bundle (std::string_view model,
                                  std::string_view domain) {
      const std::string relative = "data/models/" + std::string (model) + "/" +
                                   std::string (domain) + ".arrows";
      const std::string path = platform::asset_path (relative);
      std::ifstream input (path, std::ios::binary);
      if (!input)
        throw std::runtime_error ("could not open model bundle: " + path);
      std::optional<BundleType> loaded =
        spatial::read_bundle<BundleType> (input);
      if (!loaded)
        throw std::runtime_error ("invalid model bundle: " + path);
      return std::move (*loaded);
    }

    struct ModelCache {
      std::mutex mutex;
      std::string name;
      std::shared_ptr<LoadedModel> model;
#ifndef __EMSCRIPTEN__
      using Batch = StartupBatch<std::shared_ptr<LoadedModel>>;
      std::unordered_map<std::string_view, Batch::Pending> pending;
      std::optional<Batch> batch;
#endif
    };

    ModelCache& model_cache () {
      static ModelCache cache;
      return cache;
    }

    std::shared_ptr<LoadedModel> read_model (std::string_view model,
                                             bool need_film) {
      LoadedModel loaded {
        read_model_bundle<VertexBundle> (model, "vertices"),
        read_model_bundle<TriangleBundle> (model, "triangles"),
        read_model_bundle<PaintBundle> (model, "paints"),
        need_film ? std::optional<FilmBundle> (
                      read_model_bundle<FilmBundle> (model, "film"))
                  : std::nullopt,
      };
      if (loaded.film && loaded.film->size () != loaded.vertices.size ())
        throw std::runtime_error (
          "model film domain disagrees with vertices: " + std::string (model));
      return std::make_shared<LoadedModel> (std::move (loaded));
    }

    LoadedModel& load_model_locked (ModelCache& cache,
                                    std::string_view model,
                                    bool need_film) {
      if (cache.model && cache.name == model &&
          (!need_film || cache.model->film.has_value ()))
        return *cache.model;

      std::shared_ptr<LoadedModel> loaded;
#ifndef __EMSCRIPTEN__
      if (auto job = cache.pending.find (model); job != cache.pending.end ()) {
        loaded = job->second.get ();
        cache.pending.erase (job);
      }
#endif
      if (!loaded || (need_film && !loaded->film))
        loaded = read_model (model, need_film);
      cache.name = std::string (model);
      cache.model = std::move (loaded);
      return *cache.model;
    }
    thread_local const VehiclePaint* active_style = nullptr;

    struct PaintHsv {
      degrees_t hue = 0.0f * u::deg;
      proportion_t chroma = 0.0f * proportion[one];
      proportion_t value = 0.0f * proportion[one];
    };

    PaintHsv rgb_to_hsv (const Vec3& c) noexcept {
      const proportion_t hi = std::max ({ static_cast<float> (c[0]),
                                          static_cast<float> (c[1]),
                                          static_cast<float> (c[2]) }) *
                              proportion[one];
      const proportion_t lo = std::min ({ static_cast<float> (c[0]),
                                          static_cast<float> (c[1]),
                                          static_cast<float> (c[2]) }) *
                              proportion[one];
      const proportion_t chroma = hi - lo;
      degrees_t hue = 0.0f * u::deg;
      if (chroma > 1e-4f * proportion[one]) {
        const proportion_t r = static_cast<float> (c[0]) * proportion[one];
        const proportion_t g = static_cast<float> (c[1]) * proportion[one];
        const proportion_t b = static_cast<float> (c[2]) * proportion[one];
        if (hi == r)
          hue = (std::fmod (((g - b) / chroma).numerical_value_in (one) + 6.0f,
                            6.0f) *
                 60.0f) *
                u::deg;
        else if (hi == g)
          hue = ((((b - r) / chroma).numerical_value_in (one) + 2.0f) * 60.0f) *
                u::deg;
        else
          hue = ((((r - g) / chroma).numerical_value_in (one) + 4.0f) * 60.0f) *
                u::deg;
      }
      return { hue, chroma, hi };
    }

    degrees_t hue_distance (degrees_t a, degrees_t b) noexcept {
      const degrees_t d =
        std::fabs ((a - b).numerical_value_in (u::deg)) * u::deg;
      return d > 180.0f * u::deg ? 360.0f * u::deg - d : d;
    }

    struct ResolvedPaint {
      DisplayColor colour;
      proportion_t metallic;
      proportion_t roughness;
      proportion_t coat;
      proportion_t sheen;
      proportion_t coat_roughness;
    };
  }

  std::optional<PaintStyle> paint_style_for (const VehiclePaint* custom,
                                             PaintTarget target) noexcept {
    if (!custom || !custom->has_visual_override ())
      return std::nullopt;
    if (target == PaintTarget::Body) {
      const bool custom_paint = custom->paint != 0;
      const bool custom_finish = custom->finish != PaintFinish::Gloss;
      if (!custom_paint && !custom_finish)
        return std::nullopt;
      PaintStyle style;
      style.target = PaintTarget::Body;
      if (custom_paint) {
        const auto paints = customization_palettes::vehicle_paints ();
        style.body_colour = paints[custom->paint % paints.size ()].colour;
      }
      style.finish = custom->finish;
      style.override_finish = custom_paint || custom_finish;
      return style;
    }
    if (custom->rims == RimStyle::Stock)
      return std::nullopt;
    PaintStyle style;
    style.target = PaintTarget::Wheel;
    style.rims = custom->rims;
    return style;
  }

  ScopedVehicleStyle::ScopedVehicleStyle (const VehiclePaint* style) noexcept
      : m_previous (active_style) {
    active_style = style;
  }

  ScopedVehicleStyle::~ScopedVehicleStyle () noexcept {
    active_style = m_previous;
  }

  const VehiclePaint* active_vehicle_style () noexcept {
    return active_style;
  }

  void clear_cache () {
    ModelCache& cache = model_cache ();
    const std::lock_guard lock (cache.mutex);
    cache.name.clear ();
    cache.model.reset ();
#ifndef __EMSCRIPTEN__
    cache.batch.reset ();
    cache.pending.clear ();
#endif
  }

  void project_uv (render::DrawList& dl,
                   const displacement_t& p,
                   const direction_t& normal) {
    const auto& n = direction_value (normal);
    const auto flat = std::hypot (n[0], n[2]);
    const direction_t across =
      flat < 0.001f ? unit_direction (Vec3 (1, 0, 0))
                    : unit_direction (Vec3 (n[2] / flat, 0, -n[0] / flat));
    const direction_t up =
      flat < 0.001f ? unit_direction (Vec3 (0, 0, 1))
                    : unit_direction (cross (n, direction_value (across)));
    const auto tile = displacement_value (p) / meters_value (material_repeat);
    dl.uv (dot (direction_value (across), tile),
           dot (direction_value (up), tile));
  }

  // The recorder and retained path share the exact same material,
  // glass ordering and vertex packing. Retained assemblies have their
  // own index stream, so they need never expand to a triangle soup.
  static void emit (const LoadedModel& loaded,
                    render::DrawList& dl,
                    const Mesh& mesh,
                    bool reversed,
                    const PaintStyle* style,
                    std::span<const ReliefPaint> textures,
                    const render::Texture* atlas,
                    render::IndexedMesh* indexed) {
    if (static_cast<std::size_t> (mesh.first_vertex) + mesh.vertex_count >
          loaded.vertices.size () ||
        static_cast<std::size_t> (mesh.first_triangle) + mesh.triangle_count >
          loaded.triangles.size ())
      throw std::out_of_range ("model assembly slice out of bounds: " +
                               std::string (mesh.model));

    const auto& positions = spatial::get<vertex_position> (loaded.vertices);
    const auto& normals = spatial::get<vertex_normal> (loaded.vertices);
    const auto& aos = spatial::get<ambient_occlusion> (loaded.vertices);
    const auto& corner_as = spatial::get<corner_a> (loaded.triangles);
    const auto& corner_bs = spatial::get<corner_b> (loaded.triangles);
    const auto& corner_cs = spatial::get<corner_c> (loaded.triangles);
    const auto& paint_ids = spatial::get<paint_index> (loaded.triangles);
    const auto& colours = spatial::get<paint_colour> (loaded.paints);
    const auto& unlits = spatial::get<paint_unlit> (loaded.paints);
    const auto& metallics = spatial::get<paint_metallic> (loaded.paints);
    const auto& roughnesses = spatial::get<paint_roughness> (loaded.paints);
    const auto& coats = spatial::get<paint_coat> (loaded.paints);
    const auto& coat_roughnesses =
      spatial::get<paint_coat_roughness> (loaded.paints);
    const auto& transmissions =
      spatial::get<paint_transmission> (loaded.paints);
    const auto& sheens = spatial::get<paint_sheen> (loaded.paints);
    const auto* film_uvs =
      mesh.has_film ? &spatial::get<film_coordinates> (*loaded.film) : nullptr;
    const auto* wears =
      mesh.has_film ? &spatial::get<surface_wear> (*loaded.film) : nullptr;

    // What lets light through (glass, a lamp's lens is lit) is drawn
    // blended and leaves the depth to what stands behind it: its colour's
    // alpha is how much of its own tint it puts over that.
    const auto see_through = [&] (std::size_t p) {
      return transmissions[p] > 0.5f * proportion[one] &&
             unlits[p].numerical_value_in (one) == 0;
    };
    // The caller chooses the pass and haze. The palette owns the rest,
    // including the absence of a texture on a solid model.
    const render::DrawState before = dl.state ();
    const bool fogged = dl.fogged ();
    const render::DrawList::Object model (dl);
    dl.fogged (fogged);
    bool has_glass = false;
    for (std::size_t p = 0; p < loaded.paints.size (); ++p)
      if (see_through (p)) {
        has_glass = true;
        break;
      }

    const proportion_t opaque = 1.0f * proportion[one];
    const std::size_t end_triangle =
      static_cast<std::size_t> (mesh.first_triangle) + mesh.triangle_count;

    // Pre-resolve every paint slot when a live PaintStyle override is active.
    std::vector<ResolvedPaint> resolved;
    if (style) {
      const std::size_t n = loaded.paints.size ();
      resolved.resize (n);
      std::vector<std::size_t> counts (n, 0);
      for (std::size_t t = mesh.first_triangle; t < end_triangle; ++t) {
        const std::size_t p = paint_ids[t].numerical_value_in (one);
        if (p < n)
          ++counts[p];
      }
      for (std::size_t p = 0; p < n; ++p) {
        const auto& rgb = colours[p].numerical_value_ref_in (one);
        resolved[p] = {
          .colour = DisplayColor (rgb[0], rgb[1], rgb[2]),
          .metallic = metallics[p],
          .roughness = roughnesses[p],
          .coat = coats[p],
          .sheen = sheens[p],
          .coat_roughness = coat_roughnesses[p],
        };
      }

      const auto marked = [] (std::span<const unsigned> slots, std::size_t p) {
        return std::find (slots.begin (), slots.end (), p) != slots.end ();
      };
      if (style->target == PaintTarget::Body) {
        const auto is_candidate = [&] (std::size_t p, bool allow_neutral) {
          if (unlits[p].numerical_value_in (one) != 0)
            return false;
          if (transmissions[p] > 0.35f * proportion[one])
            return false;
          if (mesh.repaint)
            return marked (mesh.repaint->body, p);
          if (sheens[p] > 0.15f * proportion[one])
            return false;
          const PaintHsv hsv =
            rgb_to_hsv (colours[p].numerical_value_ref_in (one));
          if (hsv.value < 0.18f * proportion[one])
            return false;
          if (metallics[p] > 0.70f * proportion[one] &&
              hsv.chroma < 0.12f * proportion[one])
            return false;
          if (!allow_neutral)
            return hsv.chroma >= 0.08f * proportion[one];
          return coats[p] >= 0.30f * proportion[one] &&
                 hsv.value >= 0.30f * proportion[one];
        };

        std::optional<std::size_t> dom;
        std::size_t best_count = 0;
        for (const bool allow_neutral : { false, true }) {
          for (std::size_t p = 0; p < n; ++p) {
            if (counts[p] > best_count && is_candidate (p, allow_neutral)) {
              best_count = counts[p];
              dom = p;
            }
          }
          if (dom)
            break;
        }

        if (dom) {
          const PaintHsv dom_hsv =
            rgb_to_hsv (colours[*dom].numerical_value_ref_in (one));
          const bool dom_neutral = dom_hsv.chroma < 0.08f * proportion[one];
          for (std::size_t p = 0; p < n; ++p) {
            if (!is_candidate (p, dom_neutral))
              continue;
            const PaintHsv hsv =
              rgb_to_hsv (colours[p].numerical_value_ref_in (one));
            const bool same_family =
              mesh.repaint || (p == *dom) ||
              (!dom_neutral && hsv.chroma >= 0.07f * proportion[one] &&
               hue_distance (hsv.hue, dom_hsv.hue) <= 32.0f * u::deg);
            if (!same_family)
              continue;

            if (style->body_colour) {
              const scale_factor_t shade =
                std::clamp ((hsv.value /
                             std::max (0.12f * proportion[one], dom_hsv.value))
                              .numerical_value_in (one),
                            0.58f,
                            1.12f) *
                scale_factor[one];
              const DisplayColor scaled =
                scale_display (*style->body_colour, shade);
              resolved[p].colour = {
                std::clamp (scaled.red, 0.0f, 1.0f),
                std::clamp (scaled.green, 0.0f, 1.0f),
                std::clamp (scaled.blue, 0.0f, 1.0f),
              };
            }
            if (style->override_finish) {
              switch (style->finish) {
              case PaintFinish::Gloss:
                resolved[p].metallic = 0.18f * proportion[one];
                resolved[p].roughness = 0.24f * proportion[one];
                resolved[p].coat = 0.85f * proportion[one];
                resolved[p].coat_roughness = 0.04f * proportion[one];
                break;
              case PaintFinish::Metallic:
                resolved[p].metallic = 0.72f * proportion[one];
                resolved[p].roughness = 0.20f * proportion[one];
                resolved[p].coat = 0.90f * proportion[one];
                resolved[p].coat_roughness = 0.05f * proportion[one];
                break;
              case PaintFinish::Matte:
                resolved[p].metallic = 0.04f * proportion[one];
                resolved[p].roughness = 0.74f * proportion[one];
                resolved[p].coat = 0.0f * proportion[one];
                resolved[p].coat_roughness = 0.40f * proportion[one];
                break;
              }
            }
          }
        }
      } else if (style->target == PaintTarget::Wheel &&
                 style->rims != RimStyle::Stock) {
        const DisplayColor rim_col =
          customization_palettes::rim_swatch (style->rims);
        proportion_t rim_met = 0.75f * proportion[one];
        proportion_t rim_rough = 0.24f * proportion[one];
        proportion_t rim_coat = 0.50f * proportion[one];
        switch (style->rims) {
        case RimStyle::Chrome:
          rim_met = 0.96f * proportion[one];
          rim_rough = 0.09f * proportion[one];
          rim_coat = 0.65f * proportion[one];
          break;
        case RimStyle::MatteBlack:
          rim_met = 0.12f * proportion[one];
          rim_rough = 0.68f * proportion[one];
          rim_coat = 0.05f * proportion[one];
          break;
        case RimStyle::RallyGold:
          rim_met = 0.78f * proportion[one];
          rim_rough = 0.22f * proportion[one];
          rim_coat = 0.70f * proportion[one];
          break;
        case RimStyle::ArcticWhite:
          rim_met = 0.08f * proportion[one];
          rim_rough = 0.26f * proportion[one];
          rim_coat = 0.80f * proportion[one];
          break;
        case RimStyle::Stock:
          break;
        }
        for (std::size_t p = 0; p < n; ++p) {
          if (unlits[p].numerical_value_in (one) != 0 ||
              transmissions[p] > 0.35f * proportion[one])
            continue;
          if (mesh.repaint) {
            if (!marked (mesh.repaint->rim, p))
              continue;
          } else {
            // Rubber tyres are dark and matte. Metal rims and hubs are
            // brighter or metallic.
            const PaintHsv hsv =
              rgb_to_hsv (colours[p].numerical_value_ref_in (one));
            if (hsv.value < 0.20f * proportion[one] &&
                metallics[p] < 0.25f * proportion[one])
              continue;
          }
          resolved[p].colour = rim_col;
          resolved[p].metallic = rim_met;
          resolved[p].roughness = rim_rough;
          resolved[p].coat = rim_coat;
        }
      }
    }

    using render::SurfaceDetail;
    if (mesh.surfaces && mesh.surfaces->paints.size () != loaded.paints.size ())
      throw std::out_of_range ("surface table does not match model palette: " +
                               std::string (mesh.model));
    if (mesh.surfaces || !textures.empty ())
      dl.set_texture (atlas);
    std::vector<const ReliefPaint*> tiles;
    if (!textures.empty ()) {
      tiles.resize (loaded.paints.size ());
      for (const auto& tile : textures)
        tiles.at (tile.paint) = &tile;
    }
    // The paint and UV projection belong to the triangle. Split only
    // when they change and reuse the packed form on adjacent faces.
    struct Packed {
      std::uint32_t key = UINT32_MAX;
      std::uint32_t index = 0;
    };
    std::vector<Packed> packed;
    if (indexed) {
      // Remember the last use on each projection. A rounded seam
      // often alternates between two planes as it crosses triangles.
      packed.resize (std::size_t (mesh.vertex_count) * (mesh.surfaces ? 3 : 1));
      indexed->vertices.reserve (mesh.vertex_count);
      indexed->indices.reserve (std::size_t (mesh.triangle_count) * 3);
    }
    const render::Texture* bound = nullptr;
    for (const bool clear : { false, true }) {
      if (clear && !has_glass)
        break;
      render::DrawState state = before;
      state.glass = clear;
      state.blend = clear || before.blend;
      state.depth_write = !clear && before.depth_write;
      dl.state (state);
      std::uint32_t first = 0;
      if (indexed)
        first = static_cast<std::uint32_t> (indexed->indices.size ());
      else
        dl.begin (render::Prim::Triangles);
      std::size_t active = loaded.paints.size ();
      auto tag = SurfaceDetail::Plain;
      meters_t period {};
      for (std::size_t t = mesh.first_triangle; t < end_triangle; ++t) {
        const std::size_t p = paint_ids[t].numerical_value_in (one);
        if (p >= loaded.paints.size ())
          throw std::out_of_range ("model triangle paint index out of range");
        if (has_glass && see_through (p) != clear)
          continue;
        const auto* tile = tiles.empty () ? nullptr : tiles[p];
        if (active != p) {
          active = p;
          if (bound != (tile ? tile->texture : nullptr)) {
            dl.end ();
            bound = tile ? tile->texture : nullptr;
            dl.set_texture (bound ? bound : atlas, bound != nullptr);
            dl.begin (render::Prim::Triangles);
          }
          const bool lit = unlits[p].numerical_value_in (one) == 0;
          dl.lit (lit);
          if (mesh.surfaces) {
            tag = !bound && lit && !clear ? mesh.surfaces->paints[p]
                                          : SurfaceDetail::Plain;
            if (tag != SurfaceDetail::Plain)
              period = render::surface_period (tag);
          }
          const proportion_t transmission = transmissions[p];
          if (!resolved.empty ()) {
            const ResolvedPaint& rp = resolved[p];
            dl.color (rp.colour, clear ? opaque - 0.7f * transmission : opaque);
            dl.material (
              rp.metallic, rp.roughness, rp.coat, rp.sheen, rp.coat_roughness);
          } else {
            const auto& rgb = colours[p].numerical_value_ref_in (one);
            dl.color (DisplayColor (rgb[0], rgb[1], rgb[2]),
                      clear ? opaque - 0.7f * transmission : opaque);
            dl.material (metallics[p],
                         roughnesses[p],
                         coats[p],
                         sheens[p],
                         coat_roughnesses[p]);
          }
        }
        const std::array<std::uint16_t, 3> corners {
          corner_as[t].numerical_value_in (one),
          reversed ? corner_cs[t].numerical_value_in (one)
                   : corner_bs[t].numerical_value_in (one),
          reversed ? corner_bs[t].numerical_value_in (one)
                   : corner_cs[t].numerical_value_in (one),
        };
        for (auto local : corners)
          if (local >= mesh.vertex_count)
            throw std::out_of_range ("model corner outside its assembly");
        const auto face_normal = [&] {
          const auto pt = [&] (int i) -> displacement_t {
            return displacement (
              positions[mesh.first_vertex + corners[i]].numerical_value_in (
                u::m));
          };
          return cross (pt (1) - pt (0), pt (2) - pt (0));
        };
        // Project each face onto its largest assembly-space plane.
        // Rounded corners can share a smooth normal across a UV seam.
        // Keep V along Z on the sides and top, as on trailer planks.
        constexpr unsigned no_tile = 3;
        unsigned plane = no_tile;
        if (mesh.surfaces) {
          if (tag != SurfaceDetail::Plain &&
              !(wears && std::any_of (
                           corners.begin (), corners.end (), [&] (auto index) {
                             return (*wears)[mesh.first_vertex + index] >=
                                    SurfaceWear {};
                           }))) {
            const auto n = face_normal ().numerical_value_in (u::m * u::m);
            plane = std::abs (n[0]) > std::abs (n[1]) ? 0u : 1u;
            if (std::abs (n[2]) > std::abs (n[plane]))
              plane = 2;
          }
          dl.surface_detail (plane == no_tile ? SurfaceDetail::Solid : tag);
        }
        const auto key = static_cast<std::uint32_t> (p * 4 + plane);
        const auto first_slot =
          std::size_t (plane == no_tile ? 0u : plane) * mesh.vertex_count;
        std::optional<direction_t> across, along_grain;
        if (bound && tile->grain) {
          const auto face = face_normal ();
          const auto tangent = cross (*tile->grain, face);
          const auto n = face.numerical_value_in (u::m * u::m);
          const auto t = tangent.numerical_value_in (u::m * u::m);
          if (length2 (t) > length2 (n) * 0.001f) {
            across = unit_direction (normalized (t));
            along_grain = unit_direction (
              normalized (cross (n, direction_value (*across))));
          }
        }
        for (const std::uint16_t local : corners) {
          if (indexed) {
            Packed& slot = packed[first_slot + local];
            if (slot.key == key) {
              indexed->indices.push_back (slot.index);
              continue;
            }
            slot.key = key;
            slot.index = static_cast<std::uint32_t> (indexed->vertices.size ());
            indexed->indices.push_back (slot.index);
          }
          const std::size_t v =
            static_cast<std::size_t> (mesh.first_vertex) + local;
          dl.normal (unit_direction (reversed
                                       ? -normals[v].numerical_value_in (one)
                                       : normals[v].numerical_value_in (one)));
          dl.occlusion (aos[v]);
          if (plane != no_tile) {
            const auto pt =
              positions[v].numerical_value_in (u::m) / meters_value (period);
            dl.uv (pt[plane == 0 ? 1 : 0], pt[plane == 2 ? 1 : 2]);
            dl.worn (-1.f);
          } else if (along_grain) {
            const auto pt = positions[v].numerical_value_in (u::m) /
                            meters_value (material_repeat);
            dl.uv (dot (pt, direction_value (*across)),
                   dot (pt, direction_value (*along_grain)));
            dl.worn (-1.0f);
          } else if (bound) {
            project_uv (
              dl,
              displacement (positions[v].numerical_value_ref_in (u::m)),
              unit_direction (normals[v].numerical_value_ref_in (one)));
            dl.worn (-1.0f);
          } else if (film_uvs && wears) {
            const auto& uv = (*film_uvs)[v].numerical_value_ref_in (u::m);
            dl.uv (uv[0], uv[1]);
            dl.worn ((*wears)[v].numerical_value_in (one));
          } else {
            dl.uv (0.0f, 0.0f);
            dl.worn (-1.0f);
          }
          const auto offset =
            displacement (positions[v].numerical_value_in (u::m));
          if (indexed)
            indexed->vertices.push_back (dl.pack_vertex (offset));
          else
            dl.vertex (offset);
        }
      }
      if (indexed) {
        const auto end = static_cast<std::uint32_t> (indexed->indices.size ());
        if (end > first)
          indexed->runs.push_back ({ state, nullptr, first, end - first });
      } else
        dl.end ();
    }
  }

  void record (render::DrawList& dl,
               const Mesh& mesh,
               bool reversed,
               const PaintStyle* style,
               std::span<const ReliefPaint> textures,
               const render::Texture* atlas) {
    ModelCache& cache = model_cache ();
    const std::lock_guard lock (cache.mutex);
    const auto& loaded = load_model_locked (cache, mesh.model, mesh.has_film);
    auto active = mesh;
    if (!atlas)
      active.surfaces = nullptr;
    emit (loaded,
          dl,
          active,
          reversed,
          style,
          textures,
          active.surfaces ? atlas : nullptr,
          nullptr);
  }

  static render::IndexedMesh
  pack (const LoadedModel& loaded, const Mesh& mesh, const PaintStyle* style) {
    render::DrawList attributes;
    render::IndexedMesh indexed;
    emit (loaded, attributes, mesh, false, style, {}, nullptr, &indexed);
    return indexed;
  }

  void preload_actors (std::span<const Mesh> actor_models) {
#ifdef __EMSCRIPTEN__
    render::preload_surface_detail ();
#else
    if (parallel_width () < 2) {
      render::preload_surface_detail ();
      return;
    }
    ModelCache& cache = model_cache ();
    const std::lock_guard lock (cache.mutex);
    if (cache.batch)
      return;
    auto& batch = cache.batch.emplace ();
    const bool details = render::surface_detail_enabled ();
    if (details) {
      // Start the atlas first so the first character and the fleet can
      // share it. The renderer consumes the bytes during upload.
      batch.add ([] {
        render::preload_surface_detail ();
        return std::shared_ptr<LoadedModel> {};
      });
    }
    for (Mesh mesh : actor_models) {
      if (!details)
        mesh.surfaces = nullptr;
      cache.pending.emplace (mesh.model, batch.add ([mesh] {
        auto loaded = read_model (mesh.model, mesh.has_film);
        loaded->primary = mesh;
        loaded->packed = pack (*loaded, mesh, nullptr);
        return loaded;
      }));
    }
    // A single worker shares the loading interval with forest generation.
    // It never locks the foreground cache or accesses a device.
    batch.start (1);
#endif
  }

  render::IndexedMesh prepare (const Mesh& mesh,
                               const PaintStyle* style,
                               const render::Texture* atlas) {
    ModelCache& cache = model_cache ();
    const std::lock_guard lock (cache.mutex);
    auto& loaded = load_model_locked (cache, mesh.model, mesh.has_film);
    // A background preload packs UVs and selectors without ever
    // seeing device resources. Bind the caller's atlas on first use.
    auto active = mesh;
    if (!atlas)
      active.surfaces = nullptr;
    auto result =
      !style && loaded.primary == active && !loaded.packed.indices.empty ()
        ? std::exchange (loaded.packed, {})
        : pack (loaded, active, style);
    if (active.surfaces)
      for (auto& run : result.runs)
        run.texture = atlas;
    return result;
  }

  render::MeshPtr
  bake (render::Renderer& r, const Mesh& mesh, const PaintStyle* style) {
    const auto* atlas = mesh.surfaces ? render::surface_detail (r) : nullptr;
    return r.create_indexed_mesh (prepare (mesh, style, atlas));
  }

  render::MeshPtr bake_body (render::Renderer& r,
                             const Mesh& mesh,
                             const VehiclePaint* custom) {
    const auto style = paint_style_for (custom, PaintTarget::Body);
    return bake (r, mesh, style ? &*style : nullptr);
  }

  render::MeshPtr bake_wheel (render::Renderer& r,
                              const Mesh& mesh,
                              const VehiclePaint* custom) {
    const auto style = paint_style_for (custom, PaintTarget::Wheel);
    return bake (r, mesh, style ? &*style : nullptr);
  }

  Mat4 body_frame (const position_t& position,
                   const direction_t& forward,
                   const direction_t& up) {
    // Normalized again: a pose's forward is only nearly unit.
    const direction_t ahead =
      unit_direction (normalized (direction_value (forward)));
    const direction_t left = unit_direction (
      normalized (cross (direction_value (up), direction_value (ahead))));
    return Mat4::translation (position_value (position)) *
           Mat4::basis (direction_value (left),
                        cross (direction_value (ahead), direction_value (left)),
                        direction_value (ahead));
  }
}
