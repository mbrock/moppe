#ifndef MOPPE_RENDER_RENDERER_HH
#define MOPPE_RENDER_RENDERER_HH

#include <moppe/color.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/curves.hh>
#include <moppe/render/dial.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/forest_kinds.hh>
#include <moppe/render/ground_contact.hh>
#include <moppe/render/local_light.hh>
#include <moppe/render/rain_roof.hh>
#include <moppe/render/texture_pixels.hh>
#include <moppe/render/types.hh>
#include <moppe/render/viewport.hh>
#include <moppe/shared/snow_melt.hh>
#include <moppe/terrain/domain.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace moppe {
  namespace render {
    struct SlugGlyphData;
    struct Survey;
    class TextList;

    // Keep an articulated part's translation in its parent's frame until
    // the camera (or shadow focus) has been subtracted. At 70 km a float
    // steps by nearly 8 mm, enough to move a helmet by several pixels.
    struct MeshTransform {
      Mat4 local;
      position_t origin {};
      // A solid foreground layer can fade away while it still casts.
      // Keep glass and surface reflectance independent of this value.
      proportion_t dissolve {};
      // Per-instance RGB multipliers in the vertex colour space. The same
      // retained foliage can turn gold without rebuilding its triangles.
      DisplayColor tint { 1.f, 1.f, 1.f };

      Mat4 relative_to (const Vec3& eye) const {
        auto relative = local;
        const auto offset = position_value (origin) - eye;
        for (int i = 0; i < 3; ++i)
          relative.set (3, i, offset[i] + local.at (3, i));
        return relative;
      }
    };

    // The ground sheet's shore lane: the distance to the waterline over a
    // band this wide on either side of it, counted negative under water, so
    // the lane is a half at the line, 1 on ground far from water, and 0 on
    // a bed far from its shore.
    inline constexpr float terrain_shore_band_metres = 8.0f;

    inline float terrain_shore_lane (float metres, bool submerged) {
      const float reach =
        std::clamp (metres / terrain_shore_band_metres, 0.0f, 1.0f);
      return 0.5f + (submerged ? -0.5f : 0.5f) * reach;
    }

    inline float terrain_shore_metres (float lane) {
      return (2.0f * lane - 1.0f) * terrain_shore_band_metres;
    }

    // Keep an interior in colour while its surroundings recede. The
    // centre uses the nearest world image to the camera, +Z faces out.
    struct Cutaway {
      position_t centre {};
      direction_t forward = unit_direction (Vec3 (0, 0, 1));
      meters_t half_x {}, half_z {}, height {};
      proportion_t amount {};
    };

    // Grass and occasional ferns on the forest floor. There is no plant list
    // and no mesh: the backend walks ground tiles around the camera and grows
    // whatever the terrain's own canopy, moisture, and trail fields say
    // stands there. The optional interaction footprint lets the current mover
    // part those generated blades without turning them into retained objects.
    struct UndergrowthParams {
      seconds_t time = 0.0f * u::s;
      proportion_t cloud_cover = 0.0f * proportion[one];
      meters_t reach = 52.0f * u::m; // from the camera
      // Art-directed scale over the field's own answer.
      scale_factor_t density = 1.0f * scale_factor[one];
      position_t interaction_position {};
      meters_t interaction_radius = 0.0f * u::m;
      // Independent building footprints. No vegetation under a floor,
      // shorter sparser grass in its optional trodden margin.
      struct Floor {
        position_t centre {};
        direction_t along = unit_direction (Vec3 (1, 0, 0));
        meters_t half_x {};
        meters_t half_z {};
        meters_t margin {};
      };
      static constexpr std::size_t floor_count = 3;
      std::array<Floor, floor_count> floors {};
      // The trodden circle of the nearest player's fire ring.
      position_t hearth {};
      meters_t hearth_radius {};
    };

    // Default clip distances in metres for the reversed-Z projection.
    inline constexpr float camera_near_m = 0.15f;
    inline constexpr float camera_far_m = 9000.0f;

    // Per-frame environment.  The view matrix already includes the
    // camera-shake rotation; the right/up/forward basis is derived
    // from it and replaces the old GL_MODELVIEW_MATRIX readback for
    // billboards.
    struct FrameParams {
      Mat4 view;
      Mat4 proj; // reversed-Z perspective
      // Depth reconstruction follows the active lens, including the
      // short near plane inside a cab and long views from altitude.
      meters_t near_plane = camera_near_m * u::m;
      meters_t far_plane = camera_far_m * u::m;
      position_t camera_pos;
      // Use the surface below the actual eye, including a detached
      // camera, when deciding what can resolve ground-scale detail.
      meters_t ground_clearance {};
      direction_t cam_right, cam_up, cam_forward;
      // In an overhead view, part foreground branches along the line
      // of sight. Zero keeps the unmodified photographic view.
      meters_t sight_depth {};
      DisplayColor clear_color; // also the fog/haze color
      attenuation_t fog_scale = 0.0f / u::m;
      direction_t sun_dir; // world space, toward the sun
      // Art-directed sun products.  Ambient is the strength/color fed
      // into the shaders' cool-sky / warm-ground hemisphere fill.
      DisplayColor sun_diffuse;
      DisplayColor sun_specular;
      DisplayColor ambient;
      // Art-direction multiplier applied after automatic exposure.  Tools can
      // favor legibility without changing adaptation for normal gameplay.
      scale_factor_t exposure_bias = 1.0f * scale_factor[one];
      duration_t elapsed {};
      proportion_t cloud_cover = 0.0f * proportion[one];
      // The weather (game/weather.hh): mist lying in the valleys, 0..1,
      // and rain, 1 a drizzle and up to 2.5 a downpour. Backends without
      // them draw neither.
      proportion_t mist = 0.0f * proportion[one];
      scale_factor_t rain = 0.0f * scale_factor[one];
      bool winter = false;
      SnowMelt snow_melt {};
      // Puddles on the ground, from none to all it can hold.
      proportion_t wetness = 0.0f * proportion[one];
      // Ruts here stand full whatever the weather.
      bool standing_water = false;
      RainRoofs rain_roofs {};
      // How much of the sun the camera can actually see; the game
      // raymarches the terrain and folds in cloud cover. Drives the
      // present pass's lens flare.
      proportion_t sun_visibility = 0.0f * proportion[one];
      // The sky itself, where `sun_dir` is only the key light (the moon,
      // at night): toward the true sun and the moon, the celestial pole
      // and how far the stars have turned about it, and how brightly the
      // moon shines. A zero `sky_sun_dir` means the sun is the key light
      // and it is day.
      direction_t sky_sun_dir;
      direction_t sky_moon_dir = unit_direction (Vec3 (0, -1, 0));
      direction_t sky_pole = unit_direction (Vec3 (0, 1, 0));
      radians_t sky_turn = 0.0f * u::rad;
      proportion_t moonlight = 0.0f * proportion[one];
      // One warm point light -- a campfire: its position, how far it
      // reaches (none: no lamp), and its colour at full strength.
      position_t lamp_pos;
      meters_t lamp_reach = 0.0f * u::m;
      DisplayColor lamp_color;
      std::span<const LocalLight> lights;
      scale_factor_t scene_scale = 1.0f * scale_factor[one];
      scale_factor_t render_scale_override = 0.0f * scale_factor[one];
      // Millions of scene pixels; zero, no budget.
      float scene_megapixel_budget = 0.0f;
      // Frames a second to hold by drawing the scene smaller than those
      // rules ask, down to the effective minimum share
      // (render/dynamic_resolution.hh). Zero draws it as asked.
      frequency_t frame_rate_target = 0.0f * u::Hz;
      proportion_t minimum_scene_share = 0.f * proportion[one];
      scale_factor_t vegetation_detail = 1.f * scale_factor[one];
      bool bloom = true;
      bool auto_exposure = true;
      bool lens_flare = true;
      RockView rock_view = RockView::off;
      // Development profiling and GPU capture should ignore loading/UI-only
      // frames and measure the complete world render.
      bool profile = false;
      displacement_t eye_residual {};
      Cutaway cutaway {};
      // Distance to a subject followed by the lens, when known.
      meters_t subject_distance {};
      // Cull with this frame's ground masks, including on the first
      // view of the world. The grass draws after the opaque blockers.
      std::optional<UndergrowthParams> undergrowth {};
      // Borrowed only for begin_frame, like the lights.
      ContactView contact_view = ContactView::off;
      std::span<const GroundContact> contacts {};
      std::span<const TyreMark> tyre_marks {};

      // Narrow only for shader clocks. Wave phase and differences
      // between frames still need every step after a long ride.
      seconds_t animation_time () const {
        return value_cast<float> (elapsed);
      }

      // The shaders subtract camera_pos before projecting. Apply only
      // the sub-grid remainder here. The previous projection then
      // retains the correct remainder for motion vectors too.
      Mat4 relative_view () const {
        auto relative = view;
        const auto shift =
          view.transform_vector (-displacement_value (eye_residual));
        for (int i = 0; i < 3; ++i)
          relative.set (3, i, shift[i]);
        return relative;
      }
    };

    // A bounded sun-shadow reading for the current camera neighborhood.
    // Geometry becomes unit-blind only at the backend boundary: callers keep
    // the focus as a position point and the reach as a length quantity.
    struct ShadowCascade {
      Mat4 light_view_proj;
      Mat4 focus_light_view_proj;
      position_t focus;
      meters_t radius = 160.0f * u::m;
    };

    // Two cascades share the sun's map: a sharp one over the camera's
    // neighbourhood and a coarse one reaching out to the haze, so shadows
    // reach as far as a glider can see instead of stopping at a radius.
    struct LocalShadowParams {
      static constexpr std::size_t near = 0, far = 1;
      std::array<ShadowCascade, 2> cascades;
    };

    // Both light shafts and occlusion use the same camera rays as the
    // scene, including landing shake and changes of lens.
    struct LightShaftParams {
      direction_t sun_dir; // toward the sun
      DisplayColor sun_color;
      magnitude_t strength = 1.0f * one;
      meters_t max_distance = 140.0f * u::m;
    };

    // A foundation blocks skylight at ground level even when the wall
    // itself is out of frame. Relative to the eye in the nearest period.
    struct Footing {
      displacement_t centre;
      direction_t forward;
      meters_t half_width;
      meters_t half_depth;
      proportion_t shade;
    };

    // Each level adds a source of nearby reflected light. A device can
    // use a lower level if it cannot trace through actual scene geometry.
    enum class IndirectLight { off, screen, terrain, trace };

    // Ambient occlusion on opaque surfaces before water and glass.
    struct OpaqueLighting {
      magnitude_t strength = 1.0f * one;
      meters_t radius = 1.6f * u::m;
      meters_t near_plane = camera_near_m * u::m;
      meters_t far_plane = camera_far_m * u::m;
      std::array<Footing, 8> footings {};
      std::size_t footing_count = 0;
      bool use_terrain = true;
    };

    // The local, wave-displaced water at the camera, not the world's sea
    // datum. The grade reads the scene's depth before temporal resolve.
    struct UnderwaterParams {
      meters_t water_level = 0.0f * u::m;
      meters_t near_plane = camera_near_m * u::m;
      meters_t far_plane = camera_far_m * u::m;
    };

    // Photographic depth of field over the temporally resolved HDR scene.
    struct DepthOfFieldParams {
      meters_t focus_distance = 10.0f * u::m;
      points_t max_blur = 0.0f * u::pt;
      proportion_t near_strength = 0.0f * proportion[one];
      proportion_t far_strength = 0.0f * proportion[one];
      meters_t near_plane = camera_near_m * u::m;
      meters_t far_plane = camera_far_m * u::m;
    };

    // World-change-time terrain setup.  Heights/normals are the same
    // arrays the CPU-side physics samples, so sim and render cannot
    // diverge.
    struct TerrainParams {
      int width; // grid samples
      int height;
      Vec3 scale;      // grid step x/z; y is one metre per height unit
      float sea_level; // world metres
      // This world's own land relief: the metres between sea level and its
      // highest ground. Altitude material bands are fractions of it, so a
      // gentle world and an alpine one both grade from meadow to snowfield
      // rather than reading the same absolute metre thresholds.
      float land_relief = 400.0f;
      float shadow_strength;
      float fog_scale;
    };

    enum class TerrainLod : uint8_t {
      Subdivided,
      Native,
      Stride2,
      Stride4,
      Stride8,
      Count
    };

    // A terrain draw covers either a whole chunk or one square patch of it.
    inline constexpr int terrain_chunk_cells = 128;
    inline constexpr int terrain_patch_cells = 32;

    // One culled terrain chunk instance.  The two distances describe
    // where this level morphs onto the exact triangle surface of its
    // parent level, preventing pops and cracks at chunk boundaries.
    struct ChunkDraw {
      uint16_t x0, z0; // grid sample origin (multiple of `cells`)
      // Source cells along each side: terrain_chunk_cells, or
      // terrain_patch_cells where a chunk is split so its finest level
      // only covers the patches that are actually near.
      uint16_t cells = terrain_chunk_cells;
      TerrainLod lod;
      float morph_start;
      float morph_end;
      float offset_x = 0.0f;
      float offset_z = 0.0f;
    };

    struct SkyParams {
      seconds_t time;
      // How high the sun stands: a half on the horizon (shared/daylight.hh).
      proportion_t sun_height;
      proportion_t cloudiness;
      direction_t sun_dir;
      DisplayColor fog_color;
    };

    struct OceanSetup {
      meters_t level;
      position_t center;
      meters_t half_extent;
      int cells; // 300
      // Each terrain patch has a row-major 4x4 mask. A bit covers
      // eight cells square, including the samples on all four edges.
      // Empty when unknown. The outer array is in patch row order.
      static constexpr int tiles = 4;
      static constexpr int tile_cells = terrain_patch_cells / tiles;
      using Mask = std::uint16_t;
      std::vector<Mask> wet_patches {};
    };

    struct OceanParams {
      DisplayColor fog_color;
      attenuation_t fog_scale;
      displacement_t world_offset;
    };

    // One stable individual, still expressed in physical and bounded domain
    // types at the game/renderer boundary. Backends may narrow this to a packed
    // GPU record only after the semantic checks have happened here.
    struct ForestInstance {
      position_t root {};
      terrain::TerrainNormal ground_normal {};
      meters_t height {};
      meters_t crown_radius {};
      proportion_t canopy_cover {};
      proportion_t moisture {};
      // How far the leaves have turned: 0 summer green, 1 full autumn.
      proportion_t autumn {};
      // How far the stem drifts towards +x and +z for each metre it rises.
      std::array<grade_t, 2> lean {};
      std::uint32_t seed = 0;
      // Stable collision-free identity for felling and streaming sync.
      std::uint32_t id = 0;
      ForestSpecies species = ForestSpecies::Broadleaf;
      ForestAge age = ForestAge::Mature;

      // The upper half of the numbers belongs to what grows and lies under
      // the canopy. None of it is felled, traded or lived on by anything.
      static constexpr std::uint32_t undergrowth = 0x80000000u;
      bool in_canopy () const noexcept {
        return id < undergrowth;
      }

      // Dead wood keeps its own axis and girth where a living tree has
      // the ground's normal. The shader tells them apart by the length.
      void fell (const direction_t& axis, meters_t girth) {
        species = ForestSpecies::Snag;
        ground_normal = direction_value (axis) * (2.0f + meters_value (girth)) *
                        terrain::terrain_normal[one];
      }
    };

    // Optional sink for the solid stems of nearby streamed trees. Borrowed
    // only between begin_shadow_casters and end_shadow_casters. The renderer
    // already has the stand for its sun shadows and canopy illumination.
    class TrunkCasters {
    public:
      static constexpr meters_t trunk_reach = 32.f * u::m;
      virtual void trunk (const position_t& root,
                          const direction_t& axis,
                          meters_t height,
                          meters_t radius,
                          ForestSpecies species) = 0;

    protected:
      ~TrunkCasters () = default;
    };

    // At close range the sun needs the actual silhouette. Reuse the
    // colour pass's immutable indices and stream only xyz in metres.
    // Only the indices may outlive the call. Ray queries can still use
    // inexpensive proxies for the same body, without drawing them twice.
    struct ShadowSkin {
      std::span<const std::array<float, 3>> positions;
      std::span<const std::uint16_t> indices;
      std::span<const DrawList::Run> runs;
      MeshTransform model;
    };

    class DeformedCaster {
    public:
      // True requests coarse ray proxies in addition to the silhouette.
      virtual bool silhouette (const ShadowSkin& skin) = 0;
      virtual void ray_proxy (const Mesh&, const MeshTransform&) = 0;

    protected:
      ~DeformedCaster () = default;
    };

    struct ForestSetup {
      spatial_extent_t period {};
      // Cover of fallen leaves over one world period, a square lattice of
      // litter_size texels per side; empty when nothing has turned.
      std::span<const std::uint8_t> litter {};
      std::uint32_t litter_size = 0;
    };

    // Global stand-scale rasters synthesized once per world from surface
    // readings so horizon GI, far canopy darkening, and leaf litter stay
    // invariant while individual trees stream per tile.
    struct ForestStandSetup {
      spatial_extent_t period {};
      // RGBA8: R blurred closure, G crown top / 48 m, B optical density,
      // A autumn warmth.
      std::span<const std::uint8_t> closure_rgba {};
      std::uint32_t closure_size = 0;
      // RGBA8: R broadleaf share, G pine share, B pure autumn turn,
      // A conservatively dilated peak crown envelope height / 48 m.
      std::span<const std::uint8_t> species_rgba {};
      std::uint32_t species_size = 0;
      // R8 fallen leaf carpet.
      std::span<const std::uint8_t> litter {};
      std::uint32_t litter_size = 0;
    };

    // Blocks still in the parent rock share a line of fracture and a
    // lithology. A loose stone has no strike and can tumble freely.
    struct RockBed {
      plan_direction_t strike {};
      proportion_t limestone {};
      bool operator== (const RockBed&) const = default;
    };

    // One rock, settled into the ground. The centre is the body's own
    // centre; the backend shapes a faceted lump of this horizontal radius
    // from the seed, broader than it is tall.
    struct BoulderInstance {
      position_t centre {};
      terrain::TerrainNormal ground_normal {};
      meters_t radius {};
      proportion_t moisture {};
      std::uint32_t seed = 0;
      RockBed bed {};
    };

    struct BoulderSetup {
      spatial_extent_t period {};
    };

    // One finished frame as the display shows it: rows of 8-bit RGB, the
    // top row first, borrowed for the length of the call.
    struct FramePixels {
      int width = 0;
      int height = 0;
      std::span<const std::uint8_t> rgb;
    };

    // The renderer: a game-shaped interface, not a general RHI.  Sky,
    // ocean, terrain and the post effects are backend features with
    // dedicated shaders; a WebGPU backend reimplements this interface
    // rather than translating shaders at runtime.
    //
    // During the survey, prepare data on workers but create and upload
    // resources on the render thread between frames. The backing device
    // can still be drawing the survey while the world is being built.
    class Renderer : public DeformedRenderer {
    public:
      ~Renderer () override = default;

      // -- resources ---------------------------------------------------
      virtual TexturePtr create_texture (const TextureDesc& desc,
                                         const void* pixels) = 0;
      // Lazily builds and caches an arbitrary renderer-owned resource bundle
      // (meshes, textures, etc.) keyed by an opaque address (such as a static
      // tag variable). Safe across multiple renderers in one process and
      // released before the backend device tears down.
      template <typename T, typename Build>
      T& cached_resource (const void* key, Build&& build) {
        for (const auto& entry : m_cached_resources) {
          if (entry.first == key)
            return *static_cast<T*> (entry.second.get ());
        }
        auto owned = std::make_shared<T> (build (*this));
        T& ref = *owned;
        m_cached_resources.emplace_back (key, std::move (owned));
        return ref;
      }
      template <typename Build>
      const Texture* cached_texture (const void* key, Build&& build) {
        return cached_resource<TexturePtr> (key, std::forward<Build> (build))
          .get ();
      }
      virtual MeshPtr create_mesh (const DrawList& recorded) = 0;
      virtual MeshPtr create_indexed_mesh (const IndexedMesh& mesh) = 0;
      // Uploads Slug curve and band data once (render/slug.hh). Backends
      // without a Slug pipeline return null, and text drawn from it is
      // silently skipped.
      virtual GlyphSetPtr create_glyph_set (const SlugGlyphData& data) {
        (void)data;
        return nullptr;
      }
      // Uploads glyphs placed in the world (their quads in metres, as
      // TextList::place leaves them) for draw_world_text. Backends without
      // world text return null.
      virtual WorldTextPtr create_world_text (const TextList& text) {
        (void)text;
        return nullptr;
      }

      // -- world setup -------------------------------------------------
      virtual void
      set_terrain (const TerrainParams& params,
                   std::span<const terrain::SurfaceElevation> heights,
                   std::span<const terrain::TerrainNormal> normals) = 0;
      // Optional standing-water raster turns the ocean grid into the complete
      // surface: sea plus inland lakes. Samples are interleaved pairs of
      // (physical surface elevation, wave amplitude factor) following the
      // terrain grid; an empty description retains the single full-swell sea
      // plane.
      virtual void set_ocean (const OceanSetup& setup,
                              const TexturePixels& water_levels) = 0;
      // Water flow following the terrain grid: world velocity in metres per
      // second per sample, as (x, z, y, 0). Rivers carry downstream arrows,
      // lakes almost none, and the water shader advects its surface detail
      // along them; the vertical lane is how fast the water descends, which
      // is what whitens it. Optional; an empty description clears.
      virtual void set_water_flow (const TexturePixels& flow) {
        (void)flow;
      }
      // Sea-only travel time and direction for surface surf and wetting.
      // The raster covers the terrain's period, at its own resolution;
      // it never changes the physical water height. Empty clears it.
      virtual void set_shore_surf (const TexturePixels& surf) {
        (void)surf;
      }
      // Renderer-facing material sheets following the terrain grid. The
      // simulation retains separate typed columns; SurfacePresentation packs
      // them only at this final boundary:
      //
      //   landscape RGBA = moisture, erosion, deposition, forest cover
      //   ground RGBA = signed shore distance (terrain_shore_lane), snow
      //                 support, trail, home base
      //   plants RGBA = lichen, heather, bilberry, sphagnum
      //   more_plants RGBA = dwarf birch, sedge, alvar turf, limestone
      //   scars RGBA = fireweed, grazing, burn recency, stand recovery
      //   bedrock RG = bare basement rock, spring fen
      //
      // The sheets are RGBA8Unorm, filterable, and consumed synchronously
      // because TexturePixels borrows its source.
      enum class TerrainLayer {
        landscape,
        ground,
        plants,
        more_plants,
        scars,
        bedrock
      };
      virtual void set_terrain_layer (TerrainLayer, const TexturePixels&) {}

      // Camera-local R8 relief of the snow. 128 is untouched powder; 255
      // is a bank `depth` high. An empty image disables the window.
      virtual void set_snow_relief (plan_position_t,
                                    meters_t,
                                    meters_t,
                                    int,
                                    std::span<const std::uint8_t>) {}

      // Toroidal 8x8 window of 4x-refined fine height tiles (256x256 R32F
      // each) layered over the coarse terrain grid near the camera.
      struct FineTerrainWindow {
        int origin_tx = 0;
        int origin_tz = 0;
        int tile_coarse_cells = 64;
        int window_side = 0; // 0 disables fine terrain lookup
        std::array<std::uint16_t, 4> valid_mask {};
      };
      virtual void set_fine_terrain_window (const FineTerrainWindow& window) {
        (void)window;
      }
      virtual void upload_fine_terrain_tile (
        int slot_x,
        int slot_z,
        int tile_side,
        std::span<const terrain::SurfaceElevation> heights) {
        (void)slot_x;
        (void)slot_z;
        (void)tile_side;
        (void)heights;
      }

      // The built roads exactly (terrain::RoadSurface), for the near ground:
      // its segment rows and bucket index as RoadSurface lays them out, the
      // bucket grid's size (it divides the world's period evenly), and the
      // tread's half width, shoulder, crown, and blend in metres. Empty
      // spans clear them.
      struct RoadSetup {
        // Rows a segment: its ends, its heights and kind, its mitres.
        static constexpr std::size_t rows_per_segment = 3;
        std::span<const std::array<float, 4>> segment_rows;
        std::span<const std::uint32_t> index;
        int buckets_x = 0;
        int buckets_z = 0;
        float half_width = 3.0f;
        float shoulder = 0.75f;
        float crown = 0.025f;
        float blend = 1.5f;
        // The batters' slopes, rise over run: cut back above the
        // tread, filled out below it.
        float cut_slope = 1.0f;
        float fill_slope = 0.6f;
      };
      virtual void set_roads (const RoadSetup& setup) {
        (void)setup;
      }

      // Stable tree individuals cross once when a finished world is activated.
      // The Metal backend retains compact records and expands reusable organs
      // through object/mesh stages; other backends may choose their own
      // presentation without changing the forest plan.
      virtual void set_forest (const ForestSetup& setup,
                               std::span<const ForestInstance> instances) {
        (void)setup;
        (void)instances;
      }

      // Uploads decoupled global stand rasters (closure + litter) once at
      // world activation so streaming forest tiles never re-bake GI/cache.
      virtual void set_forest_stand (const ForestStandSetup& setup) {
        (void)setup;
      }

      // Initializes the fixed-budget GPU block pool for per-tile streaming.
      virtual void
      begin_forest_tiles (spatial_extent_t period, int tiles_x, int tiles_z) {
        (void)period;
        (void)tiles_x;
        (void)tiles_z;
      }

      // Uploads or replaces one periodic forest tile in the streaming pool.
      virtual void set_forest_tile (int tx,
                                    int tz,
                                    std::span<const ForestInstance> instances) {
        (void)tx;
        (void)tz;
        (void)instances;
      }

      // Releases a resident forest tile and retires its GPU pool blocks.
      virtual void evict_forest_tile (int tx, int tz) {
        (void)tx;
        (void)tz;
      }

      // Removes one standing tree (by its index in set_forest, or its stable
      // ForestInstance::id in streaming mode) from the GPU forest and shadows.
      virtual void remove_forest_tree (std::uint32_t tree_id) {
        (void)tree_id;
      }

      // Stable rocks cross once when a finished world is activated, like the
      // forest. Backends without a mesh pipeline may ignore them.
      virtual void set_boulders (const BoulderSetup& setup,
                                 std::span<const BoulderInstance> instances) {
        (void)setup;
        (void)instances;
      }

      // Initializes the fixed-budget GPU block pool for per-tile boulder
      // streaming.
      virtual void
      begin_boulder_tiles (spatial_extent_t period, int tiles_x, int tiles_z) {
        (void)period;
        (void)tiles_x;
        (void)tiles_z;
      }

      // Uploads or replaces one periodic boulder tile in the streaming pool.
      virtual void set_boulder_tile (
        int tx, int tz, std::span<const BoulderInstance> instances) {
        (void)tx;
        (void)tz;
        (void)instances;
      }

      // Releases a resident boulder tile and retires its GPU pool blocks.
      virtual void evict_boulder_tile (int tx, int tz) {
        (void)tx;
        (void)tz;
      }

      // -- frame -------------------------------------------------------
      virtual bool begin_frame (const FrameParams& params) = 0;
      // The loading map goes straight to the display. Only HUD drawing,
      // capture and end_frame may follow a successful survey frame.
      virtual bool supports_survey () const {
        return false;
      }
      virtual bool begin_survey_frame (const Survey&, const FrameParams&) {
        return false;
      }
      // Encode before the first scene draw. Backends without a dynamic local
      // shadow level may retain their setup-time world map.
      virtual void render_local_shadow (const LocalShadowParams&) {}
      virtual void draw_terrain (const ChunkDraw* chunks, int count) = 0;
      virtual void draw_sky (const SkyParams& params) = 0;
      virtual void draw_ocean (const OceanParams& params) = 0;
      // Optional: backends without a mesh pipeline simply grow nothing.
      virtual void draw_undergrowth () {}
      virtual void draw_forest () {}
      // Leaves drifting down where the forest's crowns have turned.
      virtual void draw_falling_leaves () {}
      virtual void draw_boulders () {}
      // Vertical nickpoint curtains; horizontal water belongs to draw_ocean.
      virtual void draw_waterfalls (const Mesh& mesh, const Mat4& model) = 0;
      // A nonzero motion id names geometry whose prior transform/vertices
      // should be retained for temporal reconstruction. IDs need only remain
      // stable within one renderer and are deliberately absent from Mesh.
      virtual void draw_mesh (const Mesh& mesh,
                              const Mat4& model,
                              uint64_t motion_id = 0) = 0;
      virtual void draw_mesh_at (const Mesh& mesh,
                                 const MeshTransform& model,
                                 uint64_t motion_id = 0) {
        draw_mesh (mesh, model.relative_to ({}), motion_id);
      }
      virtual void draw_model_glass () {}

      // How many of the scene's pixels a metre spans a metre ahead of the
      // camera of the frame begun last (its focal length in those pixels),
      // so that a caller can leave out detail finer than a pixel: a thing
      // S metres across at D metres spans S / D times this many. Zero when
      // the backend cannot say.
      virtual float scene_focal_pixels () const {
        return 0.0f;
      }
      // Only a renderer that traces stems needs CPU copies around a
      // scenic camera outside the player's collision window.
      virtual bool needs_trunk_casters () const {
        return false;
      }
      // Between these, draw_mesh draws nothing: it lends the mesh to the
      // next render_local_shadow, whose near cascade takes the sun's
      // shadow from its opaque runs (so that a car shades the ground
      // under it and its own inside). Draw lists drawn meanwhile are
      // dropped. Backends without a sun shadow map ignore both.
      virtual TrunkCasters* begin_shadow_casters () {
        return nullptr;
      }
      virtual DeformedCaster* deformed_caster (position_t) {
        return nullptr;
      }
      virtual void end_shadow_casters () {}
      virtual void draw_list (const DrawList& list, uint64_t motion_id = 0) = 0;
      // Slug lettering lying on the world's surfaces, drawn after them:
      // tested against their depth but not writing it, lit, shadowed, and
      // hazed as a matte paint, and exact at any distance and angle.
      virtual void draw_world_text (const WorldText& text) {
        (void)text;
      }
      // Labels standing at points in the world for this frame
      // (TextList::stand): facing the camera at a fixed size on screen,
      // drawn as light, and faintly where something stands in front.
      // Placed instrument graphics stay on their plane and obey depth.
      virtual void draw_world_labels (const TextList& text) {
        (void)text;
      }
      // Resolve the low-resolution 3D scene before screen-space effects. It
      // is idempotent so backend-specific callers can safely enforce the
      // boundary again before HUD/present.
      virtual void reconstruct_scene () {}
      // Resolve ambient occlusion and reflected light on opaque geometry
      // before water and glass go on top. Shafts follow the last draw.
      virtual void light_opaque_scene (const OpaqueLighting&) {}
      virtual void apply_light_shafts (const LightShaftParams&) {}
      // Absorption and in-scatter, also before reconstruction, so the
      // waterline and the scene share the same jittered depth samples.
      virtual void apply_underwater (const UnderwaterParams&) = 0;
      // Post effects; call after reconstruction and before draw_hud.
      virtual void apply_depth_of_field (const DepthOfFieldParams& params) {
        (void)params;
      }
      virtual void apply_motion_blur (float strength) = 0;
      // Slug text and vector shapes for this frame's HUD, in the same point
      // coordinates. Call before draw_hud, which paints them over its list.
      virtual void draw_hud_text (const TextList& text) {
        (void)text;
      }
      // Analytic quadratic Bézier strokes in HUD point coordinates, drawn
      // immediately into the active HUD pass.
      virtual void draw_hud_curves (const CurveList& curves) {
        (void)curves;
      }
      // Raised metalwork in the resolved HUD pass, below Slug inlays.
      virtual void draw_hud_dial (const Dial&) {}
      // 2D overlay in point coordinates, y-down, origin top-left.
      virtual void draw_hud (const DrawList& list) = 0;
      // Development capture: the backend writes the next completed frame.
      // Optional UTF-8 metadata travels in the PNG. Unsupported platforms
      // may leave this as a no-op.
      virtual void request_screenshot (const std::string& path,
                                       std::string metadata = {}) {
        (void)metadata;
        (void)path;
      }
      // Development capture: the backend hands the frame being drawn to
      // `sink` once it is complete -- before end_frame returns where the
      // device can wait for it, a frame later where it cannot. A video is
      // this asked of every frame (shared/video.hh).
      virtual void
      request_frame (std::function<void (const FramePixels&)> sink) {
        (void)sink;
      }
      virtual void end_frame () = 0;
      virtual void reset_temporal_state () {}

      // A host that paces frames by a display link offers each frame's
      // drawable before begin_frame; backends that acquire their own ignore
      // it.
      virtual void offer_platform_drawable (void* drawable) {
        (void)drawable;
      }

      // -- geometry of the play area ------------------------------------
      // A host may limit its aspect on a wide display. Scene targets and
      // HUD coordinates follow this area, not the black bars outside it.
      virtual void set_aspect_limit (float maximum) {
        (void)maximum;
      }
      virtual int width_pts () const = 0;
      virtual int height_pts () const = 0;
      virtual float scale_factor () const = 0;
      virtual Viewport viewport_pixels () const {
        return { 0,
                 0,
                 std::uint32_t (width_pts () * scale_factor ()),
                 std::uint32_t (height_pts () * scale_factor ()) };
      }
      // Active scene before resolve, valid between begin and end_frame.
      virtual Viewport scene_pixels () const {
        return viewport_pixels ();
      }

    protected:
      void clear_cached_textures () {
        clear_cached_resources ();
      }
      void clear_cached_resources () {
        m_cached_resources.clear ();
      }

    private:
      std::vector<std::pair<const void*, std::shared_ptr<void>>>
        m_cached_resources;
    };
  }
}

#endif
