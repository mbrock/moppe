#pragma once

#include <moppe/shared/figure_detail.hh>
#include <moppe/shared/model_mesh.hh>

#include <algorithm>
#include <array>
#include <span>
#include <vector>

namespace moppe::game::figure::rig {
  struct ShapeDelta {
    std::array<float, 3> position;
    std::array<float, 3> normal;
  };

  struct Body {
    std::vector<ShapeDelta> shapes;
    std::vector<std::uint16_t> corners;
    std::vector<std::uint8_t> paint_ids;
    std::vector<std::uint8_t> occlusion;
    std::vector<render::Surface> finishes;
    std::vector<std::uint8_t> coat_roughness;
    std::vector<DisplayColor> tints;
    std::vector<Detail> detail;
    std::vector<Vertex> vertices;
    std::vector<Triangle> triangles;
    std::vector<DisplayColor> colours;
  };

  // The hiker exports keys for a contiguous subset. The gardener exports
  // a complete parallel mesh, including the fingers and the mouth.
  void read (Body& out,
             const model_mesh::Mesh& body,
             std::span<const char* const> names,
             std::span<const render::SurfaceDetail> types,
             std::size_t first_key,
             std::size_t end_key);

  inline Vec3 vec (const std::array<float, 3>& a) {
    return Vec3 (a[0], a[1], a[2]);
  }

  // The rigid motion carrying a rest frame onto a posed one.
  struct Motion {
    Vec3 x, y, z, offset;

    Vec3 turn (const Vec3& v) const {
      return x * v[0] + y * v[1] + z * v[2];
    }

    Vec3 apply (const Vec3& p) const {
      return turn (p) + offset;
    }
  };

  inline Motion motion (const Frame& from, const Frame& to) {
    // to_axes * from_axesᵀ, applied as columns.
    const auto& [o, fx, fy, fz] = from;
    const auto tx = vec (to.x), ty = vec (to.y), tz = vec (to.z);
    Motion m;
    m.x = tx * fx[0] + ty * fy[0] + tz * fz[0];
    m.y = tx * fx[1] + ty * fy[1] + tz * fz[1];
    m.z = tx * fx[2] + ty * fy[2] + tz * fz[2];
    m.offset = vec (to.origin) - (m.x * o[0] + m.y * o[1] + m.z * o[2]);
    return m;
  }

  // Free edges follow the cloth simulation. Limit inward movement at
  // the arm and hips and carry the surface normal with the bend.
  inline void loose_edge (Vec3& point,
                          Vec3& normal,
                          displacement_t anchor,
                          direction_t axis,
                          displacement_t drift,
                          proportion_t along_edge,
                          meters_t span,
                          const Motion* hips = nullptr) {
    const auto d = point - displacement_value (anchor);
    const auto& down = direction_value (axis);
    const auto& pull = displacement_value (drift);
    const auto radial = d - down * dot (d, down);
    if (length2 (radial) < 1e-8f)
      return;
    // Following the elliptical waist instead of a circular tube
    // keeps lateral pulls from dragging the front through the hip.
    const auto out = normalized (
      hips ? radial + hips->z * (.75f * dot (hips->z, radial)) : radial);
    const auto delta =
      pull - out * std::min (0.f, dot (pull, out) + (hips ? .001f : .005f));
    const auto t = along_edge.numerical_value_in (one);
    point += delta * (t * t * (3.f - 2.f * t));
    normal -=
      down * (dot (normal, delta) * 6.f * t * (1.f - t) / meters_value (span));
  }

  // The shirt, its front placket and the straps share one displacement
  // field in bind space. Carry the normals through the inverse transpose
  // of that field before skinning. The pack and waist stay put.
  struct ChestWall {
    meters_t abdomen, ribs, beat;

    explicit ChestWall (const BodyPose& b) {
      const auto air = (b.breath - .42f * b.depth).numerical_value_in (one);
      const auto flow = (b.inhale - b.exhale).numerical_value_in (one);
      abdomen = .023f * u::m * (air + .027f * flow);
      ribs = .016f * u::m * air;
      beat = .00055f * u::m * b.pulse.numerical_value_in (one) *
             (.48f + b.arousal.numerical_value_in (one));
    }

    void expand (position_t& at, direction_t& normal) const {
      auto& p = position_value (at);
      auto n = direction_value (normal);
      // A pair of overlapping bands, with zero displacement and
      // slope at the belt and collar. Let the diaphragm lead.
      const auto belly = (p[1] - 1.142f) / .163f;
      const auto cage = (p[1] - 1.307f) / .194f;
      const auto lo = std::max (0.f, 1.f - belly * belly);
      const auto hi = std::max (0.f, 1.f - cage * cage);
      if (lo == 0.f && hi == 0.f)
        return;
      const auto side = (p[0] + .072f) / .107f;
      const auto apex = std::max (0.f, 1.f - side * side);
      const auto wall = meters_value (ribs + beat * apex * apex);
      const auto bow = meters_value (abdomen) * lo * lo + wall * hi * hi;
      const auto spread = 3.4f * meters_value (ribs) * hi * hi;
      const auto t = std::clamp ((p[2] + .035f) / .14f, 0.f, 1.f);
      const auto front = t * t * (3.f - 2.f * t);
      const auto d_lo = -4.f * belly * lo / .163f;
      const auto d_hi = -4.f * cage * hi / .194f;
      n[2] /= 1.f + bow * (6.f * t * (1.f - t) / .14f);
      n[0] -= n[2] * front * hi * hi * meters_value (beat) *
              (-4.f * side * apex / .107f);
      n[0] /= 1.f + spread;
      n[1] -= n[0] * p[0] * (3.4f * meters_value (ribs) * d_hi) +
              n[2] * front * (meters_value (abdomen) * d_lo + wall * d_hi);
      p[0] *= 1.f + spread;
      p[2] += front * bow;
      normal = unit_direction (normalized (n));
    }
  };

  inline auto motions (std::span<const Frame, bone_count> posed,
                       std::span<const Frame, bone_count> bind,
                       position_t pelvis) {
    const auto& origin = position_value (pelvis);
    std::array<Motion, bone_count> moves;
    for (int b = 0; b < bone_count; ++b) {
      // Stay relative to the pelvis through blending. The recording
      // matrix takes it straight into camera space without rounding
      // eyelids and lips to the nearest few millimetres.
      Frame local = posed[b];
      for (int i = 0; i < 3; ++i)
        local.origin[i] -= origin[i];
      moves[b] = motion (bind[b], local);
    }
    return moves;
  }
}
