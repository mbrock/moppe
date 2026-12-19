// Headless lab tool for Stage 2 convivial route network simulation
// (plan/rfc-016-convivial-route-networks.md). Loads a cached Moppe world
// (40, 80, 160 km, etc.), runs plan_route_graph, prints structural/living-
// structure metrics, and writes a shaded topographic + multi-tier network
// P6 PPM map (full continent or zoomed detail window) plus optional JSON.

#include <moppe/correct_math.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/land.hh>
#include <moppe/game/world_cache.hh>
#include <moppe/map/surface.hh>
#include <moppe/parallel.hh>
#include <moppe/spatial/bundle_storage.hh>
#include <moppe/terrain/domain_storage.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/route_graph.hh>
#include <moppe/terrain/torus.hh>
#include <moppe/terrain/world_recipe.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
  using namespace moppe;
  using namespace moppe::terrain;

  struct LabOptions {
    std::filesystem::path cache_dir;
    std::filesystem::path explicit_cache;
    std::filesystem::path out_ppm;
    std::filesystem::path out_detail_ppm;
    std::filesystem::path out_json;
    meters_t world_size = 80000.0f * u::m;
    int resolution = 4096;
    std::uint32_t seed = 123;
    TerrainGenerationProfile profile = TerrainGenerationProfile::Play;
    int image_size = 2048;
    int detail_size = 1536;
    meters_t detail_span = 12000.0f * u::m;
    bool has_region = false;
    plan_position_t region_center = plan_position (0.0f, 0.0f);
    meters_t region_span = 0.0f * u::m;
    RoutePlanOptions route_opts;
  };

  std::filesystem::path default_cache_dir () {
#ifdef __APPLE__
    if (const char* home = std::getenv ("HOME"); home && *home)
      return std::filesystem::path (home) / "Library" / "Caches" / "Moppe";
#else
    if (const char* xdg = std::getenv ("XDG_CACHE_HOME"); xdg && *xdg)
      return std::filesystem::path (xdg) / "moppe";
    if (const char* home = std::getenv ("HOME"); home && *home)
      return std::filesystem::path (home) / ".cache" / "moppe";
#endif
    return std::filesystem::temp_directory_path () / "moppe-cache";
  }

  LabOptions parse_args (int argc, char** argv) {
    LabOptions opt;
    opt.cache_dir = default_cache_dir ();
    for (int i = 1; i < argc; ++i) {
      const std::string_view arg = argv[i];
      auto need = [&] () -> std::string_view {
        if (i + 1 >= argc)
          throw std::invalid_argument ("missing value after " +
                                       std::string (arg));
        return argv[++i];
      };
      if (arg == "--cache-path") {
        opt.explicit_cache = need ();
      } else if (arg == "--cache-dir") {
        opt.cache_dir = need ();
      } else if (arg == "--out") {
        opt.out_ppm = need ();
      } else if (arg == "--detail-out") {
        opt.out_detail_ppm = need ();
      } else if (arg == "--detail-span") {
        opt.detail_span = std::stof (std::string (need ())) * u::m;
      } else if (arg == "--json") {
        opt.out_json = need ();
      } else if (arg == "--world-size") {
        opt.world_size = std::stof (std::string (need ())) * 1000.0f * u::m;
      } else if (arg == "--resolution") {
        opt.resolution = std::stoi (std::string (need ()));
      } else if (arg == "--seed") {
        opt.seed =
          static_cast<std::uint32_t> (std::stoul (std::string (need ())));
      } else if (arg == "--size") {
        opt.image_size = std::stoi (std::string (need ()));
      } else if (arg == "--detail-size") {
        opt.detail_size = std::stoi (std::string (need ()));
      } else if (arg == "--region") {
        const std::string val (need ());
        const std::size_t c1 = val.find (',');
        const std::size_t c2 =
          c1 == std::string::npos ? std::string::npos : val.find (',', c1 + 1);
        if (c1 == std::string::npos || c2 == std::string::npos)
          throw std::invalid_argument ("--region expects CX,CZ,SPAN in metres");
        opt.has_region = true;
        opt.region_center =
          plan_position (std::stof (val.substr (0, c1)) * u::m,
                         std::stof (val.substr (c1 + 1, c2 - c1 - 1)) * u::m);
        opt.region_span = std::stof (val.substr (c2 + 1)) * u::m;
      } else if (arg == "--rounds") {
        opt.route_opts.conductance_rounds =
          static_cast<std::uint32_t> (std::stoul (std::string (need ())));
      } else if (arg == "--macro-lattice") {
        opt.route_opts.max_macro_lattice = std::stoi (std::string (need ()));
      } else if (arg == "-h" || arg == "--help") {
        std::cout
          << "usage: route-lab [--cache-path DIR | --world-size KM --seed N]\n"
          << "                 [--out MAP.ppm] [--detail-out DETAIL.ppm]\n"
          << "                 [--json REPORT.json] [--size PX]\n"
          << "                 [--region CX,CZ,SPAN] [--detail-span M]\n";
        std::exit (0);
      } else {
        throw std::invalid_argument ("unknown option: " + std::string (arg));
      }
    }
    return opt;
  }

  struct LabWorld {
    std::unique_ptr<game::GeneratedWorld> full;
    std::optional<map::SurfaceGeometry> surface_only;
    std::optional<FloodField> flood_only;
    std::optional<DrainageGraph> drainage_only;
    std::optional<RiverNetwork> rivers_only;
    meters_t sea_level = 50.0f * u::m;
    std::uint32_t seed = 123;
    CellIndex home_base = no_cell;

    const map::SurfaceGeometry& surface () const {
      return full ? full->surface () : *surface_only;
    }
    const FloodField& flood () const {
      return full ? full->standing_water () : *flood_only;
    }
    const DrainageGraph& drainage () const {
      return full ? full->drainage () : *drainage_only;
    }
    const RiverNetwork& rivers () const {
      return full ? full->rivers () : *rivers_only;
    }
    RoadGround road_ground () const {
      if (!full)
        return {};
      const auto& readings = full->readings ();
      return {
        .forest_cover = spatial::get<map::forest_cover> (readings),
        .mire = spatial::get<map::sphagnum_abundance> (readings),
        .wetness = spatial::get<soil_wetness> (readings),
      };
    }
    std::span<const quantity<map::forest_cover[one], float>> forest () const {
      if (!full)
        return {};
      return spatial::get<map::forest_cover> (full->readings ());
    }
  };

  LabWorld load_lab_world (const LabOptions& opt) {
    LabWorld lw;
    game::WorldParams params;
    const meters_t height = extent_value (params.map_size)[1] * u::m;
    params.map_size =
      spatial_extent_in_metres (Vec3 (meters_value (opt.world_size),
                                      meters_value (height),
                                      meters_value (opt.world_size)));
    params.resolution = opt.resolution;

    auto try_dir = [&] (const std::filesystem::path& dir) -> bool {
      const auto id = game::read_world_cache_identity (dir.string ());
      if (id) {
        params.map_size = id->extent;
        params.resolution = id->resolution;
        const WorldRecipe recipe = make_world_recipe (id->extent,
                                                      id->resolution,
                                                      Seed { id->seed },
                                                      50.0f * u::m,
                                                      id->profile);
        if (auto loaded = game::try_load_world_cache (
              params, recipe, dir.string (), game::WorldCacheLoadMode::Full)) {
          lw.full = std::move (loaded);
          lw.sea_level = recipe.water_datum ();
          lw.seed = id->seed;
          lw.home_base = lw.full->trails ().plan.home_base;
          std::cerr << "route-lab: loaded full cache " << dir << "\n";
          return true;
        }
      }
      // Fallback for older cache versions (or raw surface.arrows): read
      // surface.arrows directly (domain + extent come from Arrow metadata) and
      // analyze hydrology fresh.
      const auto surf_path =
        std::filesystem::is_directory (dir) ? (dir / "surface.arrows") : dir;
      if (std::filesystem::exists (surf_path)) {
        lw.surface_only =
          spatial::read_bundle_file<map::SurfaceGeometry> (surf_path);
        lw.sea_level = 50.0f * u::m;
        lw.seed = id ? id->seed : opt.seed;
        const SurfaceElevation sea_pt = surface_elevation_point (lw.sea_level);
        lw.flood_only = analyze_standing_water (*lw.surface_only, sea_pt);
        const LakeCensus lakes = census_lakes (*lw.flood_only);
        lw.drainage_only = analyze_wet_drainage (*lw.flood_only, lakes);
        lw.rivers_only = extract_river_network (*lw.flood_only,
                                                lakes,
                                                *lw.drainage_only,
                                                visible_river_minimum_area ());
        std::cerr << "route-lab: loaded surface.arrows fallback " << surf_path
                  << "\n";
        return true;
      }
      return false;
    };

    if (!opt.explicit_cache.empty ()) {
      if (try_dir (opt.explicit_cache))
        return lw;
      throw std::runtime_error ("failed to load cached world at " +
                                opt.explicit_cache.string ());
    }

    const WorldRecipe recipe = make_world_recipe (params.map_size,
                                                  opt.resolution,
                                                  Seed { opt.seed },
                                                  50.0f * u::m,
                                                  opt.profile);
    const std::string base = game::world_cache_name (recipe, {});
    for (const std::string& suffix :
         { ".gpu-v4", ".gpu-v3", ".gpu-v2", ".metal-v2", "", ".metal-v1" }) {
      const auto dir = opt.cache_dir / (base + suffix);
      if (std::filesystem::exists (dir) && try_dir (dir))
        return lw;
    }
    throw std::runtime_error (
      "no cached world found matching requested size/seed in " +
      opt.cache_dir.string () + " (pass --cache-path DIR)");
  }

  struct Rgb {
    std::uint8_t r = 0, g = 0, b = 0;
  };

  struct Canvas {
    int size = 0;
    std::vector<std::uint8_t> px;

    explicit Canvas (int s)
        : size (s), px (static_cast<std::size_t> (s) * s * 3, 240) {}

    void blend (int x, int y, Rgb c, proportion_t alpha) {
      const proportion_t a =
        std::clamp (alpha, 0.0f * proportion[one], 1.0f * proportion[one]);
      if (x < 0 || x >= size || y < 0 || y >= size ||
          a <= 0.0f * proportion[one])
        return;
      const auto af = a.numerical_value_in (one);
      const std::size_t i =
        (static_cast<std::size_t> (y) * static_cast<std::size_t> (size) +
         static_cast<std::size_t> (x)) *
        3;
      px[i] = static_cast<std::uint8_t> (
        std::clamp (px[i] * (1.0f - af) + c.r * af, 0.0f, 255.0f));
      px[i + 1] = static_cast<std::uint8_t> (
        std::clamp (px[i + 1] * (1.0f - af) + c.g * af, 0.0f, 255.0f));
      px[i + 2] = static_cast<std::uint8_t> (
        std::clamp (px[i + 2] * (1.0f - af) + c.b * af, 0.0f, 255.0f));
    }

    void disc (pixels_t cx,
               pixels_t cy,
               pixels_t r,
               Rgb c,
               proportion_t alpha = 1.0f * proportion[one]) {
      const int x0 = static_cast<int> (
        std::floor (((cx - r) / u::px).numerical_value_in (one) - 1.0f));
      const int x1 = static_cast<int> (
        std::ceil (((cx + r) / u::px).numerical_value_in (one) + 1.0f));
      const int y0 = static_cast<int> (
        std::floor (((cy - r) / u::px).numerical_value_in (one) - 1.0f));
      const int y1 = static_cast<int> (
        std::ceil (((cy + r) / u::px).numerical_value_in (one) + 1.0f));
      for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
          const pixels_t d =
            cr::hypot (x + 0.5f - (cx / u::px).numerical_value_in (one),
                       y + 0.5f - (cy / u::px).numerical_value_in (one)) *
            u::px;
          const proportion_t cov =
            std::clamp (
              ((r + 0.6f * u::px - d) / u::px).numerical_value_in (one),
              0.0f,
              1.0f) *
            proportion[one];
          if (cov > 0.0f * proportion[one])
            blend (x, y, c, quantity_cast<proportion> (alpha * cov));
        }
    }

    void line (pixels_t ax,
               pixels_t ay,
               pixels_t bx,
               pixels_t by,
               pixels_t half_w,
               Rgb c,
               proportion_t alpha = 1.0f * proportion[one]) {
      const pixels_t dx = bx - ax;
      const pixels_t dy = by - ay;
      const auto dx_v = (dx / u::px).numerical_value_in (one);
      const auto dy_v = (dy / u::px).numerical_value_in (one);
      const auto len2 = dx_v * dx_v + dy_v * dy_v;
      const pixels_t pad = half_w + 1.2f * u::px;
      const int x0 = std::max (
        0,
        static_cast<int> (std::floor (
          ((std::min (ax, bx) - pad) / u::px).numerical_value_in (one))));
      const int x1 = std::min (
        size - 1,
        static_cast<int> (std::ceil (
          ((std::max (ax, bx) + pad) / u::px).numerical_value_in (one))));
      const int y0 = std::max (
        0,
        static_cast<int> (std::floor (
          ((std::min (ay, by) - pad) / u::px).numerical_value_in (one))));
      const int y1 = std::min (
        size - 1,
        static_cast<int> (std::ceil (
          ((std::max (ay, by) + pad) / u::px).numerical_value_in (one))));
      for (int y = y0; y <= y1; ++y) {
        const auto py = y + 0.5f - (ay / u::px).numerical_value_in (one);
        for (int x = x0; x <= x1; ++x) {
          const auto px_o = x + 0.5f - (ax / u::px).numerical_value_in (one);
          const blend_weight_t t =
            (len2 > 1e-6f
               ? std::clamp ((px_o * dx_v + py * dy_v) / len2, 0.0f, 1.0f)
               : 0.0f) *
            blend_weight[one];
          const auto tv = t.numerical_value_in (one);
          const pixels_t d =
            cr::hypot (px_o - dx_v * tv, py - dy_v * tv) * u::px;
          const proportion_t cov =
            std::clamp (
              ((half_w + 0.65f * u::px - d) / u::px).numerical_value_in (one),
              0.0f,
              1.0f) *
            proportion[one];
          if (cov > 0.0f * proportion[one])
            blend (x, y, c, quantity_cast<proportion> (alpha * cov));
        }
      }
    }

    void write_ppm (const std::filesystem::path& path) const {
      if (path.has_parent_path ())
        std::filesystem::create_directories (path.parent_path ());
      std::ofstream out (path, std::ios::binary);
      if (!out)
        throw std::runtime_error ("could not open " + path.string ());
      out << "P6\n" << size << " " << size << "\n255\n";
      out.write (reinterpret_cast<const char*> (px.data ()),
                 static_cast<std::streamsize> (px.size ()));
    }
  };

  void render_route_map (const LabWorld& world,
                         const RouteGraph& graph,
                         int img_size,
                         bool regional,
                         plan_position_t center,
                         meters_t span,
                         const std::filesystem::path& out_ppm) {
    const auto& surface = world.surface ();
    const TerrainDomain& dom = surface.domain ();
    const auto& heights = spatial::get<surface_elevation> (surface);
    const auto& depths = world.flood ().water_depths ();
    const auto& drainage = world.drainage ();
    const auto forest = world.forest ();
    const int w = static_cast<int> (dom.width ());
    const int h = static_cast<int> (dom.height ());
    const meters_t sx = dom.spacing_x ();
    const meters_t sz = dom.spacing_z ();
    const meters_t period_x = dom.period_x ();
    const meters_t period_z = dom.period_z ();
    const meters_t sea = world.sea_level;

    const meters_t view_span = regional ? span : period_x;
    const plan_position_t view_origin =
      regional ? center - plan_displacement (view_span * 0.5f, view_span * 0.5f)
               : plan_position (0.0f, 0.0f);

    SurfaceElevation max_elev = surface_elevation_point (sea + 100.0f * u::m);
    for (std::size_t i = 0; i < heights.size (); i += 16)
      max_elev = std::max (max_elev, heights[i]);
    const meters_t relief = std::max<meters_t> (
      quantity_cast<isq::height> (max_elev - surface_elevation_point (sea)),
      80.0f * u::m);
    const square_meters_t riv_thresh =
      visible_river_minimum_area () *
      std::max (1.0f, meters_value (view_span) / 16000.0f);

    Canvas canvas (img_size);
    const meters_t px_m = view_span / static_cast<float> (img_size);

    // 1. Hypsometric shaded relief + forest tint + water/rivers.
    parallel_for (
      static_cast<std::size_t> (img_size),
      16,
      [&] (std::size_t y0, std::size_t y1) {
        for (std::size_t py = y0; py < y1; ++py) {
          const meters_t wz = z_of (view_origin) + (py + 0.5f) * px_m;
          const int gz = wrap_index (
            static_cast<int> (std::floor (static_cast<float> (wz / sz))), h);
          const int gz_m = wrap_index (gz - 1, h);
          const int gz_p = wrap_index (gz + 1, h);
          for (int px_i = 0; px_i < img_size; ++px_i) {
            const meters_t wx = x_of (view_origin) + (px_i + 0.5f) * px_m;
            const int gx = wrap_index (
              static_cast<int> (std::floor (static_cast<float> (wx / sx))), w);
            const int gx_m = wrap_index (gx - 1, w);
            const int gx_p = wrap_index (gx + 1, w);
            const std::size_t cell = static_cast<std::size_t> (gz) * w + gx;
            const SurfaceElevation elev = heights[cell];
            const meters_t depth = depths[cell];
            const proportion_t rel_h =
              std::clamp (
                static_cast<float> (quantity_cast<isq::height> (
                                      elev - surface_elevation_point (sea)) /
                                    relief),
                0.0f,
                1.0f) *
              proportion[one];

            const grade_t hx = quantity_cast<grade> (
              quantity_cast<isq::height> (
                heights[static_cast<std::size_t> (gz) * w + gx_p] -
                heights[static_cast<std::size_t> (gz) * w + gx_m]) /
              (2.0f * sx));
            const grade_t hz = quantity_cast<grade> (
              quantity_cast<isq::height> (
                heights[static_cast<std::size_t> (gz_p) * w + gx] -
                heights[static_cast<std::size_t> (gz_m) * w + gx]) /
              (2.0f * sz));
            const auto hxv = hx.numerical_value_in (one);
            const auto hzv = hz.numerical_value_in (one);
            const scale_factor_t shade =
              std::clamp ((0.76f + 0.58f * hxv + 0.48f * hzv) /
                            std::sqrt (1.0f + hxv * hxv + hzv * hzv),
                          0.42f,
                          1.18f) *
              scale_factor[one];

            DisplayColor col (236.0f, 232.0f, 216.0f);
            if (depth > 1e-3f * u::m) {
              const proportion_t deep =
                std::clamp (
                  static_cast<float> (depth / (12.0f * u::m)), 0.0f, 1.0f) *
                proportion[one];
              const auto dv = deep.numerical_value_in (one);
              col = DisplayColor (std::lerp (192.0f, 152.0f, dv),
                                  std::lerp (217.0f, 188.0f, dv),
                                  std::lerp (229.0f, 212.0f, dv));
            } else if (drainage.contributing_area_at (cell) >= riv_thresh) {
              col = DisplayColor (128.0f, 176.0f, 208.0f);
            } else {
              const auto fc = cell < forest.size ()
                                ? forest[cell].numerical_value_in (one)
                                : 0.0f;
              const auto rh = rel_h.numerical_value_in (one);
              if (rh < 0.45f) {
                const auto t = rh / 0.45f;
                col = DisplayColor (std::lerp (228.0f, 234.0f, t) - 18.0f * fc,
                                    std::lerp (234.0f, 228.0f, t) - 8.0f * fc,
                                    std::lerp (214.0f, 206.0f, t) - 20.0f * fc);
              } else if (rh < 0.78f) {
                const auto t = (rh - 0.45f) / 0.33f;
                col = DisplayColor (std::lerp (232.0f, 226.0f, t),
                                    std::lerp (226.0f, 224.0f, t),
                                    std::lerp (206.0f, 220.0f, t));
              } else {
                const auto t = (rh - 0.78f) / 0.22f;
                col = DisplayColor (std::lerp (228.0f, 248.0f, t),
                                    std::lerp (228.0f, 250.0f, t),
                                    std::lerp (228.0f, 252.0f, t));
              }
              col = scale_display (col, shade);
            }
            const std::size_t out_i =
              (py * static_cast<std::size_t> (img_size) + px_i) * 3;
            canvas.px[out_i] =
              static_cast<std::uint8_t> (std::clamp (col.red, 0.0f, 255.0f));
            canvas.px[out_i + 1] =
              static_cast<std::uint8_t> (std::clamp (col.green, 0.0f, 255.0f));
            canvas.px[out_i + 2] =
              static_cast<std::uint8_t> (std::clamp (col.blue, 0.0f, 255.0f));
          }
        }
      });

    auto world_to_px =
      [&] (plan_position_t p, pixels_t& ox, pixels_t& oy) -> bool {
      meters_t dx {}, dz {};
      if (regional) {
        const plan_displacement_t d = minimum_image (p - center, graph.period);
        dx = x_of (d) + view_span * 0.5f;
        dz = z_of (d) + view_span * 0.5f;
      } else {
        dx = x_of (p);
        dz = z_of (p);
        dx -= period_x * std::floor (static_cast<float> (dx / period_x));
        dz -= period_z * std::floor (static_cast<float> (dz / period_z));
      }
      ox = static_cast<float> (dx / view_span) * static_cast<float> (img_size) *
           u::px;
      oy = static_cast<float> (dz / view_span) * static_cast<float> (img_size) *
           u::px;
      const pixels_t lim = static_cast<float> (img_size) * u::px;
      return ox >= -32.0f * u::px && ox <= lim + 32.0f * u::px &&
             oy >= -32.0f * u::px && oy <= lim + 32.0f * u::px;
    };

    const scale_factor_t scale =
      (static_cast<float> (img_size) / 2048.0f) * scale_factor[one];

    // 2. Draw ways from finest tier up to Highway so major arteries sit cleanly
    // over feeder trails and tracks.
    auto draw_tier = [&] (WayTier tier,
                          pixels_t case_w,
                          Rgb case_c,
                          pixels_t fill_w,
                          Rgb fill_c,
                          proportion_t alpha,
                          bool dashed) {
      const pixels_t jump_lim = static_cast<float> (img_size) * 0.35f * u::px;
      for (const RouteWay& way : graph.ways) {
        if (way.tier != tier || way.points.size () < 2)
          continue;
        pixels_t accum_px = 0.0f * u::px;
        for (std::size_t i = 1; i < way.points.size (); ++i) {
          pixels_t ax {}, ay {}, bx {}, by {};
          const bool va = world_to_px (way.points[i - 1], ax, ay);
          const bool vb = world_to_px (way.points[i], bx, by);
          if (!va && !vb)
            continue;
          const pixels_t seg_px =
            cr::hypot (((bx - ax) / u::px).numerical_value_in (one),
                       ((by - ay) / u::px).numerical_value_in (one)) *
            u::px;
          if (seg_px > jump_lim)
            continue;
          const auto sc = scale.numerical_value_in (one);
          const bool draw_on =
            !dashed || std::fmod ((accum_px / u::px).numerical_value_in (one),
                                  10.0f * sc) < 6.0f * sc;
          accum_px += seg_px;
          if (!draw_on)
            continue;
          if (case_w > 0.0f * u::px)
            canvas.line (ax, ay, bx, by, case_w * sc, case_c, alpha);
          canvas.line (ax, ay, bx, by, fill_w * sc, fill_c, alpha);
        }
      }
    };

    draw_tier (WayTier::FaintPath,
               0.0f * u::px,
               {},
               0.70f * u::px,
               { 132, 96, 68 },
               0.78f * proportion[one],
               true);
    draw_tier (WayTier::Trail,
               0.0f * u::px,
               {},
               1.15f * u::px,
               { 168, 62, 42 },
               0.90f * proportion[one],
               true);
    draw_tier (WayTier::ForestTrack,
               1.7f * u::px,
               { 92, 74, 52 },
               0.95f * u::px,
               { 212, 186, 134 },
               0.92f * proportion[one],
               false);
    draw_tier (WayTier::CountryRoad,
               2.5f * u::px,
               { 68, 56, 44 },
               1.55f * u::px,
               { 248, 232, 168 },
               0.96f * proportion[one],
               false);
    draw_tier (WayTier::Highway,
               3.8f * u::px,
               { 72, 32, 24 },
               2.45f * u::px,
               { 238, 128, 54 },
               0.98f * proportion[one],
               false);

    // 3. Draw convivial places + oriented vista rays.
    const auto sc = scale.numerical_value_in (one);
    const pixels_t lim = static_cast<float> (img_size) * u::px;
    for (const RoutePlace& p : graph.places) {
      pixels_t px_x {}, px_y {};
      if (!world_to_px (p.at, px_x, px_y))
        continue;
      if (px_x < 0.0f * u::px || px_x >= lim || px_y < 0.0f * u::px ||
          px_y >= lim)
        continue;

      Rgb fill { 40, 40, 40 };
      Rgb rim { 250, 248, 240 };
      pixels_t r = 3.2f * sc * u::px;
      switch (p.kind) {
      case PlaceKind::Harbor:
        fill = { 24, 86, 168 };
        r = 6.2f * sc * u::px;
        break;
      case PlaceKind::Village:
        fill = { 34, 34, 36 };
        r = 6.0f * sc * u::px;
        break;
      case PlaceKind::Crossroads:
        fill = { 204, 88, 28 };
        r = 5.6f * sc * u::px;
        break;
      case PlaceKind::Trailhead:
        fill = { 188, 38, 38 };
        r = 4.8f * sc * u::px;
        break;
      case PlaceKind::LakeOutlet:
        fill = { 42, 124, 178 };
        r = 4.4f * sc * u::px;
        break;
      case PlaceKind::Pass:
        fill = { 112, 82, 48 };
        r = 4.4f * sc * u::px;
        break;
      case PlaceKind::Sanctuary:
        fill = { 148, 28, 64 };
        r = 4.8f * sc * u::px;
        break;
      case PlaceKind::Waterfall:
        fill = { 32, 152, 208 };
        r = 4.0f * sc * u::px;
        break;
      case PlaceKind::Beach:
        fill = { 218, 178, 72 };
        r = 3.8f * sc * u::px;
        break;
      case PlaceKind::Meadow:
        fill = { 82, 154, 68 };
        r = 3.6f * sc * u::px;
        break;
      case PlaceKind::Garden:
        fill = { 48, 146, 92 };
        r = 3.2f * sc * u::px;
        break;
      case PlaceKind::Fountain:
        fill = { 62, 164, 224 };
        r = 2.8f * sc * u::px;
        break;
      case PlaceKind::Campsite:
        fill = { 196, 112, 28 };
        r = 3.6f * sc * u::px;
        break;
      case PlaceKind::Summit:
        fill = { 76, 52, 42 };
        r = 3.4f * sc * u::px;
        break;
      case PlaceKind::ViewBench:
        fill = { 128, 62, 168 };
        r = 3.0f * sc * u::px;
        break;
      case PlaceKind::Waypoint:
        fill = { 116, 108, 96 };
        r = 2.2f * sc * u::px;
        break;
      case PlaceKind::Count:
        break;
      }

      if (p.has_facing && (regional || p.kind == PlaceKind::ViewBench)) {
        const pixels_t ray_len = (regional ? 14.0f : 8.5f) * sc * u::px;
        canvas.line (px_x,
                     px_y,
                     px_x + plan_value (p.facing).x () * ray_len,
                     px_y + plan_value (p.facing).z () * ray_len,
                     1.1f * sc * u::px,
                     fill,
                     0.75f * proportion[one]);
      }

      canvas.disc (
        px_x, px_y, r + 1.3f * sc * u::px, rim, 0.92f * proportion[one]);
      canvas.disc (px_x, px_y, r, fill, 0.96f * proportion[one]);
    }

    canvas.write_ppm (out_ppm);
    std::cerr << "route-lab: wrote " << img_size << "x" << img_size
              << " map -> " << out_ppm << "\n";
  }

  void write_json (const RouteGraph& graph, const std::filesystem::path& path) {
    if (path.has_parent_path ())
      std::filesystem::create_directories (path.parent_path ());
    std::ofstream out (path);
    if (!out)
      throw std::runtime_error ("could not open " + path.string ());
    const RouteGraphReport& rep = graph.report;
    out << std::fixed << std::setprecision (2);
    out << "{\n";
    out << "  \"period_m\": [" << meters_value (x_of (graph.period)) << ", "
        << meters_value (z_of (graph.period)) << "],\n";
    out << "  \"seconds\": {\n"
        << "    \"total\": " << rep.total_seconds.numerical_value_in (u::s)
        << ",\n"
        << "    \"lattice\": " << rep.lattice_seconds.numerical_value_in (u::s)
        << ",\n"
        << "    \"centers\": " << rep.centers_seconds.numerical_value_in (u::s)
        << ",\n"
        << "    \"macro\": " << rep.macro_seconds.numerical_value_in (u::s)
        << ",\n"
        << "    \"trails\": " << rep.trails_seconds.numerical_value_in (u::s)
        << ",\n"
        << "    \"micro\": " << rep.micro_seconds.numerical_value_in (u::s)
        << "\n  },\n";
    out << "  \"nodes\": " << graph.nodes.size () << ",\n";
    out << "  \"ways\": " << graph.ways.size () << ",\n";
    out << "  \"places_total\": " << graph.places.size () << ",\n";
    out << "  \"places_by_scale\": {\"macro\": " << rep.macro_places
        << ", \"meso\": " << rep.meso_places
        << ", \"micro\": " << rep.micro_places
        << ", \"emergent\": " << rep.emergent_places
        << ", \"connected\": " << rep.connected_places << "},\n";
    out << "  \"total_switchbacks\": " << rep.total_switchbacks << ",\n";
    out << "  \"trail_half_rule_compliance\": "
        << rep.trail_half_rule_compliance.numerical_value_in (one) << ",\n";
    out << "  \"tiers\": {\n";
    for (std::size_t t = 0; t < way_tier_count; ++t) {
      const auto tier = static_cast<WayTier> (t);
      out << "    \"" << tier_spec (tier).name
          << "\": {\"ways\": " << rep.ways_by_tier[t] << ", \"km\": "
          << (rep.length_by_tier[t].numerical_value_in (u::m) / 1000.0) << "}"
          << (t + 1 < way_tier_count ? "," : "") << "\n";
    }
    out << "  },\n";
    out << "  \"places_by_kind\": {\n";
    for (std::size_t k = 0; k < place_kind_count; ++k) {
      const auto kind = static_cast<PlaceKind> (k);
      out << "    \"" << place_kind_name (kind)
          << "\": " << rep.places_by_kind[k]
          << (k + 1 < place_kind_count ? "," : "") << "\n";
    }
    out << "  }\n}\n";
  }
} // namespace

int main (int argc, char** argv) {
  try {
    const LabOptions opt = parse_args (argc, argv);
    const LabWorld world = load_lab_world (opt);

    const auto& surface = world.surface ();
    const TerrainDomain& dom = surface.domain ();
    const RoadGround rg = world.road_ground ();

    const RouteGraph graph =
      plan_route_graph (dom,
                        spatial::get<surface_elevation> (surface),
                        world.flood (),
                        world.drainage (),
                        world.rivers (),
                        rg,
                        visible_river_minimum_area (),
                        world.home_base,
                        surface_elevation_point (world.sea_level),
                        world.seed ^ 0x5d1c0a7bU,
                        opt.route_opts);

    const RouteGraphReport& rep = graph.report;
    std::cout << std::fixed << std::setprecision (2);
    std::cout << "=== RouteGraph Report ("
              << meters_value (dom.period_x ()) / 1000.0f << " x "
              << meters_value (dom.period_z ()) / 1000.0f << " km, "
              << dom.width () << "^2) ===\n";
    std::cout << "Timing: total " << rep.total_seconds.numerical_value_in (u::s)
              << "s (lattice " << rep.lattice_seconds.numerical_value_in (u::s)
              << "s, centers " << rep.centers_seconds.numerical_value_in (u::s)
              << "s, macro " << rep.macro_seconds.numerical_value_in (u::s)
              << "s, trails " << rep.trails_seconds.numerical_value_in (u::s)
              << "s, micro " << rep.micro_seconds.numerical_value_in (u::s)
              << "s)\n";
    std::cout << "Graph:  " << graph.nodes.size () << " nodes, "
              << graph.ways.size () << " ways, " << graph.places.size ()
              << " places (" << rep.macro_places << " macro, "
              << rep.meso_places << " meso, " << rep.micro_places << " micro; "
              << rep.emergent_places << " emergent; " << rep.connected_places
              << " attached)\n";
    std::cout << "Trails: " << rep.total_switchbacks << " switchbacks, "
              << (rep.trail_half_rule_compliance.numerical_value_in (one) *
                  100.0f)
              << "% half-rule compliance\n";
    std::cout << "\nWays by tier:\n";
    for (std::size_t t = 0; t < way_tier_count; ++t) {
      const auto tier = static_cast<WayTier> (t);
      std::cout << "  " << std::setw (13) << std::left << tier_spec (tier).name
                << ": " << std::setw (4) << std::right << rep.ways_by_tier[t]
                << " ways, " << std::setw (8)
                << (rep.length_by_tier[t].numerical_value_in (u::m) / 1000.0)
                << " km\n";
    }
    std::cout << "\nPlaces by kind:\n";
    for (std::size_t k = 0; k < place_kind_count; ++k) {
      if (rep.places_by_kind[k] == 0)
        continue;
      std::cout << "  " << std::setw (13) << std::left
                << place_kind_name (static_cast<PlaceKind> (k)) << ": "
                << rep.places_by_kind[k] << "\n";
    }

    if (!opt.out_ppm.empty ()) {
      render_route_map (world,
                        graph,
                        opt.image_size,
                        opt.has_region,
                        opt.region_center,
                        opt.region_span,
                        opt.out_ppm);
    }

    if (!opt.out_detail_ppm.empty ()) {
      // Pick the richest Crossroads or Trailhead / Village hub for the detail
      // panel if no explicit --region was supplied.
      plan_position_t focus = opt.region_center;
      if (!opt.has_region) {
        std::size_t best_deg = 0;
        for (const RoutePlace& p : graph.places) {
          if (p.node == no_route_node)
            continue;
          if (p.kind == PlaceKind::Crossroads || p.kind == PlaceKind::Village ||
              p.kind == PlaceKind::Trailhead) {
            const std::size_t deg = graph.incident[p.node].size ();
            if (deg > best_deg) {
              best_deg = deg;
              focus = p.at;
            }
          }
        }
      }
      render_route_map (world,
                        graph,
                        opt.detail_size,
                        true,
                        focus,
                        opt.has_region ? opt.region_span : opt.detail_span,
                        opt.out_detail_ppm);
    }

    if (!opt.out_json.empty ())
      write_json (graph, opt.out_json);

    return 0;
  } catch (const std::exception& error) {
    std::cerr << "route-lab: " << error.what () << "\n";
    return -1;
  }
}
