#include <atelier/flight/hikers.hh>
#include <atelier/flight/scene.hh>
#include <atelier/flight/shaders.hh>

#include <moppe/nhal/shader_units.hh>
#include <moppe/nhal/table.hh>
#include <moppe/terrain/noise.hh>
#include <nxtrt/buffer-group.hpp>

#include <alpine.hh>
#include <alpine_sun.hh>
#include <inlet.hh>
#include <reveal.hh>
#include <vault.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace moppe::flight {
  namespace {
    using namespace nhal;
    using Uniforms = nhal::shaders::alpine::Flight;
    using Lane = std::array<float, 4>;
    constexpr int shadow_side = 2048;
    constexpr int indices = cells * cells * 6;
    constexpr meters_t shadow_radius = 3250.0f * u::m;
    constexpr auto page_bytes = sizeof (Upload::vertices);
    static_assert (sizeof (Vertex) == 2 * sizeof (Lane));

    Buffer grid_indices (Device& device) {
      std::array<std::uint16_t, indices> data;
      int i = 0;
      for (int z = 0; z < cells; ++z) {
        for (int x = 0; x < cells; ++x) {
          const int a = z * side + x;
          // The NW-SE diagonal is also the one reconstructed by the
          // streaming worker for odd/odd vertices of the finer grid.
          for (int v : { a, a + side, a + side + 1, a, a + side + 1, a + 1 })
            data[i++] = static_cast<std::uint16_t> (v);
        }
      }
      return device.create_buffer (
        { .size = sizeof (data), .label = "Alpine grid" },
        std::as_bytes (std::span { data }));
    }

    // Mipped, repeating noise for wind, cloud and ground detail.
    Texture weather (Device& device) {
      constexpr int dim = 256;
      using Texel = std::array<std::uint8_t, 4>;
      const auto texture = device.create_texture (
        { dim, dim, Format::rgba8_unorm, usage_sampled, 1, "Weather", 9 });
      std::vector<Texel> data (dim * dim);
      const terrain::PeriodicNoise noise { 533 };
      for (int z = 0; z < dim; ++z) {
        for (int x = 0; x < dim; ++x) {
          const auto channel = [&] (int cycles, int octaves, int offset) {
            const auto v =
              noise.fbm (static_cast<float> (x * cycles) / dim + offset,
                         static_cast<float> (z * cycles) / dim,
                         { cycles, octaves, 2, 0.51f });
            return static_cast<std::uint8_t> (std::clamp (
              127.5f + 222.0f * v.numerical_value_in (one), 0.0f, 255.0f));
          };
          data[z * dim + x] = {
            channel (8, 6, 0), channel (23, 4, 8), channel (61, 3, 5), 255
          };
        }
      }
      for (int level = 0, n = dim; n; ++level, n /= 2) {
        device.write_texture (texture,
                              std::as_bytes (std::span { data }),
                              n * sizeof (Texel),
                              level);
        for (int z = 0; z < n / 2; ++z) {
          for (int x = 0; x < n / 2; ++x) {
            const auto i = 2 * (z * n + x);
            for (int c = 0; c < 4; ++c)
              data[z * (n / 2) + x][c] =
                (data[i][c] + data[i + 1][c] + data[i + n][c] +
                 data[i + n + 1][c] + 2) /
                4;
          }
        }
        data.resize ((n / 2) * (n / 2));
      }
      return texture;
    }

    Lane vector (const Vec3& v, float w = 0) {
      return { v[0], v[1], v[2], w };
    }

    Uniforms uniforms (const View& view,
                       plan_position_t focus,
                       magnitude_t aspect,
                       bool walking) {
      const auto yaw = view.yaw.numerical_value_in (u::rad);
      const auto pitch = view.pitch.numerical_value_in (u::rad);
      const direction_t right =
        unit_direction (Vec3 (std::cos (yaw), 0, -std::sin (yaw)));
      const direction_t forward =
        unit_direction (Vec3 (std::sin (yaw) * std::cos (pitch),
                              std::sin (pitch),
                              std::cos (yaw) * std::cos (pitch)));
      const auto perpendicular = [] (direction_t a, direction_t b) {
        return unit_direction (
          cross (direction_value (a), direction_value (b)));
      };
      const direction_t up = perpendicular (forward, right);
      Uniforms f {};
      f.set_eye (view.eye, view.time);
      f.set_focus (focus, view.sea);
      f.view_x = vector (direction_value (right),
                         0.553f * aspect.numerical_value_in (one));
      f.view_y = vector (direction_value (up), 0.553f);
      f.view_z = vector (direction_value (forward));
      f.grid = { side,
                 meters_value (Tile { 0, 0, rings - 1 }.spacing ()),
                 1.0f / shadow_side,
                 view.sea > 0.0f * u::m ? 3.5f : 1.0f };

      // Orthographic light projection, snapped to shadow texels to keep
      // the ground stable as the camera moves. Conventional light depth.
      const direction_t light =
        unit_direction (normalized (Vec3 (-0.69f, 0.46f, 0.67f)));
      const direction_t horizontal = unit_direction (
        normalized (cross (Vec3 (0, 1, 0), direction_value (light))));
      const position_t centre = view.eye + quantity_cast<isq::position_vector> (
                                             along (forward, 960.0f * u::m));
      const auto row = [&] (direction_t axis) {
        const auto v = direction_value (axis) / meters_value (shadow_radius);
        const auto texels = shadow_side * 0.5f;
        const auto offset = dot (v, position_value (centre));
        return vector (v, -std::round (offset * texels) / texels);
      };
      f.light_x = row (horizontal);
      f.light_y = row (perpendicular (light, horizontal));
      const auto depth =
        direction_value (light) * (-0.25f / meters_value (shadow_radius));
      f.light_z = vector (depth, 0.5f - dot (depth, position_value (centre)));
      f.sun = vector (direction_value (light));
      if (walking) {
        constexpr meters_t radius = 8.5f * u::m;
        const auto origin =
          position_value (view.eye) + 4.1f * direction_value (forward);
        const auto near_row = [&] (direction_t axis) {
          const auto v = direction_value (axis) / meters_value (radius);
          const auto pixels = Hikers::shadow_side * .5f;
          return vector (v, -std::round (dot (v, origin) * pixels) / pixels);
        };
        f.near_x = near_row (horizontal);
        f.near_y = near_row (perpendicular (light, horizontal));
        const auto z =
          direction_value (light) * (-.25f / meters_value (radius));
        f.near_z = vector (z, .5f - dot (z, origin));
        f.sun[3] = 1.f / Hikers::shadow_side;
      }
      return f;
    }

    Uniforms reflected (Uniforms f) {
      f.eye[1] = 2 * f.focus[2] - f.eye[1];
      f.view_x[1] *= -1;
      f.view_y[1] *= -1;
      f.view_z[1] *= -1;
      return f;
    }

    // Conservative sphere against the view planes, in GPU coordinates.
    bool visible (const Uniforms& f, position_t centre, meters_t radius) {
      const auto relative =
        position_value (centre) - Vec3 (f.eye[0], f.eye[1], f.eye[2]);
      const auto project = [&] (Lane axis) {
        return dot (relative, Vec3 (axis[0], axis[1], axis[2]));
      };
      const auto d = project (f.view_z);
      const auto r = meters_value (radius);
      const auto inside = [&] (Lane axis) {
        return std::abs (project (axis)) <=
               d * axis[3] + r * std::sqrt (1.0f + axis[3] * axis[3]);
      };
      return d + r > 0 && inside (f.view_x) && inside (f.view_y);
    }

    using List = std::array<Lane, cover>;
    static_assert (sizeof (List) % 256 == 0);

    struct Batch {
      std::size_t index;
      std::uint32_t count = 0;

      void add (std::span<List> lists, const Tile& tile) {
        auto& tiles = lists[index];
        const auto start = plan_value (tile.origin ());
        tiles[count++] = { start[0],
                           start[1],
                           meters_value (tile.spacing ()),
                           static_cast<float> (tile.slot () * side * side) };
      }
    };
  }

  // The host writes culling decisions directly into coherent upload
  // memory. All four views share one use of the backing. Its slot need
  // not be the allocator slot or the acquired presentation image.
  struct Scene::DrawLists {
    static constexpr std::size_t slots = 3, views = 4;
    using Storage = std::array<List, slots * views>;
    using Group = nxtrt::buffer_group<List, slots>;
    static_assert (std::is_trivial_v<Storage>);

    struct Mapping {
      Device& device;
      Buffer buffer;

      explicit Mapping (Device& d)
          : device (d),
            buffer (d.create_buffer ({ .size = sizeof (Storage),
                                       .memory = Memory::upload,
                                       .label = "Flight draw lists" })) {}

      ~Mapping () {
        device.destroy (buffer);
      }

      Storage& map () {
        auto* address = device.contents (buffer);
        if (!address)
          throw std::runtime_error ("Flight needs mapped upload storage");
        return *::new (address) Storage;
      }
    };

    Mapping mapping;
    Group ranges;
    Retirement<Group::loan> submitted;

    explicit DrawLists (Device& device)
        : mapping (device), ranges (mapping.map ()) {
      if (device.info ().frames_in_flight > slots)
        throw std::logic_error ("Flight draw list budget too small");
    }

    ~DrawLists () {
      // Normally quit has already drained every submission. An exception
      // during encoding can skip the last retirement broadcast.
      if (ranges.in_use ())
        mapping.device.wait_idle ();
    }
  };

  Scene::Scene (nhal::Device& device, terrain::ElevationField field)
      : m_device (device), m_tiles (std::move (field)),
        m_lists (std::make_unique<DrawLists> (device)) {
    const auto& code = shaders ();
    RenderPipelineDesc desc;
    desc.depth_format = Format::d32_float;
    desc.color_formats[0] = device.surface_format ();
    const auto build = [&] (const Program& program, Stages stage) {
      desc.program = &program;
      desc.vertex = stage.vertex;
      desc.fragment = stage.fragment;
      return device.create_render_pipeline (desc);
    };
    m_ground = build (nhal::shaders::alpine::program, code.ground);
    m_lake = build (nhal::shaders::inlet::program, code.lake);
    desc.depth_write = false;
    m_sky = build (nhal::shaders::vault::program, code.sky);
    desc.blend[0] = Blend::alpha;
    desc.depth_compare = CompareOp::always;
    m_reveal = build (nhal::shaders::reveal::program, code.reveal);
    desc.blend[0] = Blend::none;
    desc.color_count = 0;
    desc.depth_write = true;
    desc.depth_compare = CompareOp::less_equal;
    desc.depth_bias = 2;
    desc.slope_scaled_depth_bias = 1.55f;
    m_light = build (nhal::shaders::alpine_sun::program, code.light);

    m_indices = grid_indices (device);
    m_atlas = device.create_buffer (
      { .size = capacity * page_bytes, .label = "Height pages" });
    m_shadows = device.create_texture ({ shadow_side,
                                         shadow_side,
                                         Format::d32_float,
                                         usage_depth | usage_sampled,
                                         1,
                                         "Ridge shadows" });
    m_weather = weather (device);
    device.flush_resources ();
  }

  Scene::~Scene () {
    for (auto texture :
         { m_depth, m_mirror_depth, m_mirror, m_weather, m_shadows })
      if (texture)
        m_device.destroy (texture);
    for (auto buffer : { m_indices, m_atlas })
      m_device.destroy (buffer);
    for (auto pipeline : { m_light, m_ground, m_lake, m_sky, m_reveal })
      m_device.destroy (pipeline);
  }

  void Scene::resize () {
    const auto w = m_device.surface_width (), h = m_device.surface_height ();
    if (w == m_width && h == m_height)
      return;
    if (m_depth) {
      m_device.destroy (m_depth);
      m_device.destroy (m_mirror);
      m_device.destroy (m_mirror_depth);
    }
    const auto mw = std::max (1u, w / 2), mh = std::max (1u, h / 2);
    m_depth = m_device.create_texture (
      { w, h, Format::d32_float, usage_depth, 1, "View depth" });
    m_mirror_depth = m_device.create_texture (
      { mw, mh, Format::d32_float, usage_depth, 1, "Reflection depth" });
    m_mirror = m_device.create_texture ({ mw,
                                          mh,
                                          m_device.surface_format (),
                                          usage_render_target | usage_sampled,
                                          1,
                                          "Lake reflection" });
    m_width = w;
    m_height = h;
  }

  void Scene::install (Tiles&& tiles) {
    m_tiles = std::move (tiles);
    m_stats = {};
  }

  void Scene::prepare_walk () {
    if (!m_hikers)
      m_hikers = std::make_unique<Hikers> (m_device);
  }

  void Scene::retire (nhal::timeline::Frame frame) {
    m_lists->submitted.collect (frame.serial, [] (const auto&) {});
  }

  void Scene::draw (nhal::timeline::Frame frame,
                    const View& view,
                    Texture chart,
                    proportion_t opacity,
                    const Trail* trail) {
    if (trail && !m_hikers)
      throw std::logic_error ("Prepare the walkers before acquiring a frame");
    resize ();
    auto& d = m_device;
    const auto eye = plan (view.eye);
    const auto pages = m_tiles.follow (eye, view.synchronous);
    m_stats.uploads += pages.size ();
    if (!pages.empty ())
      ++m_stats.scrolls;
    for (const auto& page : pages) {
      const auto tile = d.allocate (page_bytes);
      std::memcpy (tile.data, page.vertices.data (), page_bytes);
      d.copy_to_buffer (m_atlas, page.patch.tile.slot () * page_bytes, tile);
    }

    auto f = uniforms (view,
                       m_tiles.focus (eye),
                       static_cast<float> (m_width) / m_height * one,
                       trail);
    if (trail) {
      const auto feet = m_hikers->prepare (*trail, view.time);
      f.left_boot = feet[0];
      f.right_boot = feet[1];
      f.other_left = feet[2];
      f.other_right = feet[3];
    }
    const auto mirror = reflected (f);
    auto writer = m_lists->ranges.try_borrow ();
    if (!writer)
      throw std::logic_error ("Frame admitted before draw list retirement");
    Batch sun { 0 }, direct { 1 }, water { 2 }, reflection { 3 };
    for (const auto& patch : m_tiles.patches ()) {
      const auto tile = patch.tile;
      const meters_t size = cells * tile.spacing ();
      const meters_t half = size * 0.5f;
      const plan_position_t midpoint =
        tile.origin () + plan_displacement (half, half);
      const position_t centre =
        at_height (midpoint, (patch.low + patch.high) * 0.5f);
      const meters_t radius = size * 0.71f + (patch.high - patch.low) * 0.5f;
      if (patch.high >= view.sea) {
        if (length (displacement_value (centre - view.eye)) <
            meters_value (shadow_radius * 2.8f + radius))
          sun.add (writer->writable (), tile);
        if (visible (mirror, centre, radius))
          reflection.add (writer->writable (), tile);
        if (visible (f, centre, radius))
          direct.add (writer->writable (), tile);
      }
      if (patch.low < view.sea &&
          visible (f, at_height (midpoint, view.sea), size * 0.71f))
        water.add (writer->writable (), tile);
    }
    m_stats.patches = direct.count;
    auto read = std::move (*writer).seal (DrawLists::views);
    const auto first = read.id ().slot * DrawLists::views;
    m_lists->submitted.retire (frame.serial, std::move (read));

    const auto draw_grid = [&] (const Batch& batch, Pipeline pipeline) {
      if (!batch.count)
        return;
      d.set_pipeline (pipeline);
      d.set_buffer (
        1, m_lists->mapping.buffer, (first + batch.index) * sizeof (List));
      d.set_buffer (2, m_atlas);
      d.draw_indexed (m_indices, IndexType::uint16, indices, batch.count);
    };

    RenderPassDesc shadow;
    shadow.depth = { m_shadows, Load::clear, Store::store, 1.0f };
    shadow.label = "Ridge shadows";
    d.begin_render_pass (shadow);
    d.set_uniforms (0, f);
    draw_grid (sun, m_light);
    d.end_render_pass ();

    if (trail) {
      shadow.depth.texture = m_hikers->shadow ();
      shadow.label = "Walking shadows";
      d.begin_render_pass (shadow);
      d.set_uniforms (0, f);
      m_hikers->draw (true);
      d.end_render_pass ();
    }

    const auto draw_view = [&] (Texture target,
                                Texture depth,
                                const Uniforms& camera,
                                const Batch& land,
                                bool reflected) {
      RenderPassDesc pass;
      pass.color_count = 1;
      pass.colors[0].texture = target;
      pass.depth = { depth };
      pass.label = reflected ? "Lake reflection" : "Overflight";
      d.begin_render_pass (pass);
      d.set_uniforms (0, camera);
      d.set_texture (0, m_shadows);
      d.set_texture (1, m_weather);
      d.set_texture (3, trail ? m_hikers->shadow () : m_shadows);
      draw_grid (land, m_ground);
      if (trail)
        m_hikers->draw (false);
      if (!reflected && water.count) {
        d.set_texture (2, m_mirror);
        draw_grid (water, m_lake);
      }
      d.set_pipeline (m_sky);
      d.draw (3);
      if (!reflected && chart) {
        nhal::shaders::reveal::Reveal reveal {};
        reveal.set_opacity (opacity);
        d.set_pipeline (m_reveal);
        d.set_uniforms (0, reveal);
        d.set_texture (0, chart);
        d.draw (3);
      }
      d.end_render_pass ();
    };
    if (water.count)
      draw_view (m_mirror, m_mirror_depth, mirror, reflection, true);
    draw_view (d.backbuffer (), m_depth, f, direct, false);
  }
}
