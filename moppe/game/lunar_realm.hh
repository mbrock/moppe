#ifndef MOPPE_GAME_LUNAR_REALM_HH
#define MOPPE_GAME_LUNAR_REALM_HH

#include <moppe/game/build_steps.hh>
#include <moppe/gfx/math.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>
#include <moppe/render/text.hh>

#include <cstddef>
#include <optional>
#include <vector>

namespace moppe::game {
  // Playable, walkable, and flyable Mare Tranquillitatis lunar surface and
  // Tranquility Base landmark site visited by flying the NASA Space Shuttle
  // past Earth's stratosphere. Keeps Earth's world resident and untouched so
  // Trans-Lunar Injection (TLI) and Trans-Earth Injection (TEI) switch
  // cleanly with zero reload.
  class LunarRealm {
  public:
    // High base elevation places the camera cleanly above sky.lisp's orbital
    // transition (space-frac = 1.0) for a pure starfield vacuum sky.
    static constexpr meters_t base_elevation = 4200.0f * u::m;
    static constexpr meters_t domain_extent = 2400.0f * u::m;
    static constexpr std::size_t grid_resolution = 320;
    static constexpr scale_factor_t lunar_gravity_scale =
      0.165f * scale_factor[one];

    // Automatic and on-demand orbital transfer altitude thresholds.
    static constexpr meters_t earth_tli_altitude = 2600.0f * u::m;
    static constexpr meters_t earth_tli_prompt_altitude = 450.0f * u::m;
    static constexpr meters_t moon_tei_altitude = 1500.0f * u::m;
    static constexpr meters_t moon_tei_prompt_altitude = 120.0f * u::m;

    struct Crater {
      plan_position_t center {};
      meters_t radius {};
      meters_t depth {};
      meters_t rim_height {};
      meters_t central_peak {};
    };

    struct Boulder {
      position_t position {};
      meters_t radius {};
      radians_t yaw {};
      std::uint32_t seed = 0;
    };

    LunarRealm ();

    const map::SurfaceGeometry& surface () const noexcept {
      return m_surface;
    }
    const mov::TrunkField& trunks () const noexcept {
      return m_trunks;
    }
    mov::TrunkField& trunks () noexcept {
      return m_trunks;
    }

    // Center of the flat Mare Tranquillitatis landing apron.
    position_t landing_pad () const;
    direction_t landing_heading () const;
    // Graceful orbital approach pose descending toward Tranquility Base.
    position_t approach_position () const;
    // Key Tranquility Base monument positions on the lunar surface.
    position_t flag_position () const;
    position_t plaque_position () const;
    position_t lm_position () const;
    position_t lrv_position () const;
    position_t alsep_position () const;

    // Dramatic Apollo-angle unfiltered solar direction (~26 deg elevation)
    // and Blue Marble Earthrise direction high in the lunar sky.
    static direction_t sun_direction ();
    static direction_t earth_direction ();

    meters_t elevation_at (plan_position_t at) const;
    direction_t normal_at (plan_position_t at) const;
    // True when `at` stays well inside the playable lunar basin.
    bool in_bounds (plan_position_t at) const;
    // Gently clamps horizontal positions so the player never leaves the basin.
    plan_position_t clamp_to_basin (plan_position_t at) const;

    const std::vector<Crater>& craters () const noexcept {
      return m_craters;
    }
    const std::vector<Boulder>& boulders () const noexcept {
      return m_boulders;
    }

    // Prepare one upload per frame during ascent. A direct arrival
    // can finish any remaining work before the first lunar draw.
    void prepare_meshes (render::Renderer& r, const render::Font* font);
    void ensure_meshes (render::Renderer& r, const render::Font* font);
    void clear_gpu ();

    // Submits near lunar terrain chunks and Tranquility Base structures to the
    // real-time directional sun shadow map.
    void cast_shadows (render::Renderer& r, const position_t& camera);

    // Draws the cratered lunar regolith, Tranquility Base landmarks, boulders,
    // commemorative plaque lettering, and the 3D sunlit Blue Marble Earth.
    void draw (render::Renderer& r, const position_t& camera, seconds_t time);

    // Draws additive Earth atmosphere halo, crisp vacuum solar disc, and
    // Tranquility Base telemetry beacons.
    void
    draw_glows (render::Renderer& r, const position_t& camera, seconds_t time);

  private:
    struct TerrainChunk {
      position_t center {};
      meters_t radius {};
      render::MeshPtr mesh;
    };

    void generate_surface ();
    void populate_landmarks ();
    BuildSteps bake_meshes (render::Renderer& r);
    void bake_earth_orb (render::Renderer& r);
    void bake_tranquility_base (render::Renderer& r, const render::Font* font);
    void bake_boulders (render::Renderer& r);

    map::SurfaceGeometry m_surface;
    mov::TrunkField m_trunks;
    std::vector<Crater> m_craters;
    std::vector<Boulder> m_boulders;
    position_t m_landing_pad {};
    position_t m_flag_pos {};
    position_t m_plaque_pos {};
    position_t m_lm_pos {};
    position_t m_lrv_pos {};
    position_t m_alsep_pos {};

    bool m_gpu_ready = false;
    render::TexturePtr m_regolith_tex;
    std::vector<TerrainChunk> m_chunks;
    render::MeshPtr m_earth_mesh;
    render::MeshPtr m_landmarks_mesh;
    render::MeshPtr m_boulders_mesh;
    render::WorldTextPtr m_plaque_text;
    std::optional<BuildSteps> m_bake;
  };
}

#endif
