#include <atelier/flight/hikers.hh>
#include <atelier/flight/shaders.hh>
#include <atelier/flight/trail.hh>

#include <moppe/shared/customization.hh>
#include <moppe/shared/figure.hh>

#include <hiker.hh>
#include <hiker_sun.hh>

#include <algorithm>
#include <new>
#include <stdexcept>

namespace moppe::flight {
  Hikers::Hikers (nhal::Device& device) : m_device (device) {
    using namespace nhal;
    const auto triangles = game::figure::triangles ();
    std::vector<std::uint16_t> corners;
    corners.reserve (triangles.size () * 3);
    for (const auto& face : triangles)
      for (auto index : face.vertex)
        corners.push_back (index);
    const auto data = std::as_bytes (std::span (corners));
    m_indices = device.create_buffer (
      { .size = data.size (), .label = "Walking rig" }, data);

    const auto& code = shaders ();
    RenderPipelineDesc desc;
    desc.program = &nhal::shaders::hiker::program;
    desc.vertex = code.hiker.vertex;
    desc.fragment = code.hiker.fragment;
    desc.depth_format = Format::d32_float;
    desc.color_formats[0] = device.surface_format ();
    m_colour = device.create_render_pipeline (desc);

    desc.program = &nhal::shaders::hiker_sun::program;
    desc.vertex = code.silhouette.vertex;
    desc.fragment = {};
    desc.color_count = 0;
    desc.depth_compare = CompareOp::less_equal;
    desc.depth_bias = 2;
    desc.slope_scaled_depth_bias = 1.35f;
    m_light = device.create_render_pipeline (desc);
    m_shadow = device.create_texture ({ shadow_side,
                                        shadow_side,
                                        Format::d32_float,
                                        usage_depth | usage_sampled,
                                        1,
                                        "Boot shadows" });
    device.flush_resources ();
  }

  Hikers::~Hikers () {
    m_device.destroy (m_indices);
    m_device.destroy (m_shadow);
    m_device.destroy (m_colour);
    m_device.destroy (m_light);
  }

  Hikers::Soles Hikers::prepare (const Trail& trail, seconds_t time) {
    Soles soles {};
    m_count = 0;
    for (auto pose : trail.walkers ()) {
      const auto slot = m_count;
      if (slot == m_poses.size ())
        throw std::logic_error ("Too many walkers for the trail");
      // Solve locally. A millimetre of boot roll must survive a long tour.
      m_origin = pose.position;
      pose.position = {};
      const auto k =
        game::pose_on_ground (pose, time, false, &trail.ground (), m_origin);
      for (int i = 0; i < 2; ++i) {
        const auto foot = k.heel[i] + (k.toe[i] - k.heel[i]) * .5f;
        const auto p = position_value (m_origin) + position_value (foot);
        soles[slot * 2 + i] = { p[0], p[1], p[2], .49f };
      }
      const bool alternate = (slot == 1) != trail.second ();
      const auto outfit =
        alternate ? game::Outfit::rust_jacket : game::Outfit::blue_jacket;
      auto style = game::AvatarCustomization::from_outfit (outfit);
      style.neckerchief =
        alternate ? game::Neckerchief::Spruce : game::Neckerchief::Honey;
      if (alternate) {
        style.hairstyle = game::HairStyle::Swept;
        style.physique = game::Physique::Lean;
      }
      const game::figure::ScopedAvatar custom (&style);
      const game::figure::ScopedStream stream (*this, slot, time);
      m_recorder.clear ();
      game::figure::draw (m_recorder, k, outfit);
    }
    return soles;
  }

  bool Hikers::draw_deformed (const render::DeformedMesh& mesh, std::uint64_t) {
    // DeformedMesh is borrowed only for this call. Copy once into the
    // slot's arena, which is held until the allocator's GPU watch fires.
    struct Vertex {
      std::array<float, 4> point, normal, colour;
    };
    static_assert (sizeof (Vertex) == 48);
    auto& pose = m_poses.at (m_count++);
    pose.skin = m_device.allocate (mesh.vertices.size () * sizeof (Vertex));
    pose.runs.assign (mesh.runs.begin (), mesh.runs.end ());
    auto* out = static_cast<Vertex*> (pose.skin.data);
    const auto base = position_value (m_origin);
    constexpr float scale = 1.f / 255.f;
    for (const auto& v : mesh.vertices) {
      ::new (out++) Vertex {
        { base[0] + v.px, base[1] + v.py, base[2] + v.pz, v.wind * scale },
        { v.nx, v.ny, v.nz, v.surface.roughness * scale },
        { v.color.r * scale,
          v.color.g * scale,
          v.color.b * scale,
          v.surface.metallic * scale }
      };
    }
    return true;
  }

  void Hikers::draw (bool shadow) {
    m_device.set_pipeline (shadow ? m_light : m_colour);
    for (std::size_t i = 0; i < m_count; ++i) {
      m_device.set_buffer (1, m_poses[i].skin);
      for (const auto& run : m_poses[i].runs)
        m_device.draw_indexed (
          m_indices, nhal::IndexType::uint16, run.count, 1, run.first);
    }
  }
}
