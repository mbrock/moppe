#include <moppe/shared/gardener.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/shared/cecilia_model.hh>
#include <moppe/shared/figure_rig.hh>
#include <moppe/shared/gardener_model.hh>
#include <moppe/shared/marcel_model.hh>
#include <moppe/shared/mbrock_model.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace moppe::game::gardener {
  namespace {
    namespace model = gardener_model;
    namespace rig = figure::rig;
    using rig::vec;
    using Moves = std::array<rig::Motion, figure::bone_count>;

    // Each row is a rigid rotation and the translation expressed as
    // half a pure quaternion times that rotation. Blend both together
    // so wrists keep their volume even when turned across the forearm.
    struct Dual {
      std::array<magnitude_t, 4> rotation {};
      displacement_t offset {};
      meters_t scalar {};

      auto axis () const {
        return Vec3 (scalar_value (rotation[0]),
                     scalar_value (rotation[1]),
                     scalar_value (rotation[2]));
      }

      static Dual from (const rig::Motion& m) {
        const std::array axis { m.x, m.y, m.z };
        const auto trace = m.x[0] + m.y[1] + m.z[2];
        auto v = Vec3 {};
        auto w = 0.f;
        if (trace > 0) {
          const auto a = 2.f * std::sqrt (1.f + trace);
          w = .25f * a;
          v = Vec3 (m.y[2] - m.z[1], m.z[0] - m.x[2], m.x[1] - m.y[0]) / a;
        } else {
          const int i = m.x[0] > m.y[1] ? (m.x[0] > m.z[2] ? 0 : 2)
                                        : (m.y[1] > m.z[2] ? 1 : 2);
          const int j = (i + 1) % 3, k = (i + 2) % 3;
          const auto a =
            2.f * std::sqrt (1.f + axis[i][i] - axis[j][j] - axis[k][k]);
          v[i] = .25f * a;
          v[j] = (axis[i][j] + axis[j][i]) / a;
          v[k] = (axis[i][k] + axis[k][i]) / a;
          w = (axis[j][k] - axis[k][j]) / a;
        }
        const auto r = v;
        return { { r[0] * one, r[1] * one, r[2] * one, w * one },
                 displacement (.5f * (m.offset * w + cross (m.offset, v))),
                 -.5f * dot (m.offset, v) * u::m };
      }

      void apply (Posed& vertex) const {
        const auto v = axis ();
        const auto w = scalar_value (rotation[3]);
        const auto& d = displacement_value (offset);
        const auto scale = 2.f / (dot (v, v) + w * w);
        const auto turn = [&] (const auto& a) {
          return a + cross (v, cross (v, a) + w * a) * scale;
        };
        vertex.point = displacement (
          turn (displacement_value (vertex.point)) +
          (w * d - meters_value (scalar) * v + cross (v, d)) * scale);
        vertex.normal = unit_direction (turn (direction_value (vertex.normal)));
      }
    };

    struct Joints {
      Moves motion;
      std::array<Dual, figure::bone_count> dual;

      explicit Joints (const AvatarSkeleton& k)
          : motion (
              rig::motions (figure::pose (k), model::rest_frames, k.pelvis)) {
        for (std::size_t i = 0; i < dual.size (); ++i)
          dual[i] = Dual::from (motion[i]);
      }

      void apply (const figure::Vertex& v, Posed& vertex) const {
        if (v.weight[1] == 0.f) {
          const auto& m = motion[v.bone[0]];
          vertex.point =
            displacement (m.apply (displacement_value (vertex.point)));
          vertex.normal =
            unit_direction (m.turn (direction_value (vertex.normal)));
          return;
        }
        // Antipodal quaternions describe the same rotation. Keep the
        // four weights on the same hemisphere as the strongest bone.
        const auto& first = dual[v.bone[0]];
        Dual sum;
        for (int i = 0; i < 4 && v.weight[i] > 0.f; ++i) {
          const auto& q = dual[v.bone[i]];
          const auto alignment =
            dot (q.axis (), first.axis ()) +
            scalar_value (q.rotation[3] * first.rotation[3]);
          const auto w = alignment < 0.f ? -v.weight[i] : v.weight[i];
          for (int j = 0; j < 4; ++j)
            sum.rotation[j] += w * q.rotation[j];
          sum.offset += w * q.offset;
          sum.scalar += w * q.scalar;
        }
        sum.apply (vertex);
      }
    };

    // The hem crosses both thighs. As a knee comes up it catches the
    // front of the skirt near that knee. In a seat the panel must span
    // the lap, including the space between the legs.
    struct Skirt {
      struct Leg {
        displacement_t hip;
        direction_t down;
        blend_weight_t folded;
      };
      std::array<Leg, 2> legs;
      displacement_t drift;

      explicit Skirt (const AvatarSkeleton& k) : drift (k.hem_sway) {
        for (int side : { 0, 1 }) {
          const auto thigh =
            quantity_cast<isq::displacement> (k.knee[side] - k.hip[side]);
          const auto down = direction_of (thigh);
          const auto flex =
            dot (direction_value (down), direction_value (k.forward));
          legs[side] = { quantity_cast<isq::displacement> (k.hip[side] -
                                                           k.pelvis),
                         down,
                         smoothstep (.12f, .9f, flex) * blend_weight[one] };
        }
      }

      // Tuck the covered lengths of leg and the stretch shorts into
      // the same hip crease. A full-radius rigid thigh would cut the
      // upper front of the dress when sitting or leaning over the wheel.
      void
      tuck (const Moves& moves, const figure::Vertex& v, Posed& vertex) const {
        const auto bind = vec (v.position);
        const auto n = vec (v.normal);
        const auto& thigh = moves[figure::thigh + (bind[0] > 0.f)];
        const auto& hip = moves[figure::pelvis];
        const auto t = smoothstep (.745f, .945f, bind[1]);
        const auto axis = direction_value (legs[bind[0] > 0.f].down);
        const auto compression = smoothstep (-.17f, .49f, dot (axis, hip.y)) *
                                 smoothstep (.71f, .81f, bind[1]);
        const auto centre = Vec3 (std::copysign (.10f, bind[0]), bind[1], 0.f);
        const auto tucked = bind + (centre - bind) * (.62f * compression);
        const auto point = thigh.apply (tucked);
        const auto normal = thigh.turn (n);
        vertex.point = displacement (point + (hip.apply (tucked) - point) * t);
        vertex.normal = unit_direction (normal + (hip.turn (n) - normal) * t);
      }

      void
      drape (const Moves& moves, const figure::Vertex& v, Posed& vertex) const {
        const auto bind = vec (v.position);
        const auto n = vec (v.normal);
        const auto cloth = .96f - bind[1];
        const auto side = smoothstep (-.137f, .137f, bind[0]);
        const auto front = smoothstep (-.075f, .055f, bind[2]);
        const auto& hips = moves[figure::pelvis];
        const auto anchor =
          cloth < 0.f ? displacement_value (vertex.point) : hips.apply (bind);
        const auto fixed =
          cloth < 0.f ? direction_value (vertex.normal) : hips.turn (n);
        // Blend the two sides in space. One quaternion across widely
        // spread legs can flip as the moving knee passes the saddle.
        const auto curve = smoothstep (0.f, .30f, cloth);
        const auto draw = smoothstep (-.046f, .187f, cloth);
        auto p = anchor;
        auto normal = fixed;
        for (int i : { 0, 1 }) {
          const auto& thigh = moves[figure::thigh + i];
          const auto flex = legs[i].folded.numerical_value_in (one);
          const auto width = i ? side : 1.f - side;
          const auto bend = width * (curve + front * flex * (draw - curve));
          p += (thigh.apply (bind) - anchor) * bend;
          normal += (thigh.turn (n) - fixed) * bend;
        }
        p +=
          displacement_value (drift) * (.8f * smoothstep (.085f, .292f, cloth));
        // Follow the exterior of each thigh even when the cloth would
        // otherwise pass through its centre as the knee bends. Use the
        // outward direction of the pattern to keep the correction smooth.
        for (int i : { 0, 1 }) {
          const auto& thigh = moves[figure::thigh + i];
          const auto& leg = legs[i];
          const auto d = p - displacement_value (leg.hip);
          const auto& axis = direction_value (leg.down);
          const auto along = std::clamp (dot (d, axis), 0.f, .43f);
          const auto radial = d - along * axis;
          const auto radius = .112f - .066f * along;
          const auto out =
            normalized (thigh.x * (.6f * bind[0]) + thigh.z * bind[2]);
          const auto edge = (i ? 1.f : -1.f) * bind[0];
          const auto contact =
            smoothstep (-.05f, .062f, edge) * smoothstep (-.068f, .026f, cloth);
          const auto gap = radius - dot (out, radial);
          p += out * (std::max (0.f, gap) * contact);
        }
        vertex.point = displacement (p);
        vertex.normal = unit_direction (normal);
      }
    };

    // The front lock is rooted behind the left ear and falls over
    // the shoulder. Only its free length follows the cloth simulation.
    void
    swing (const AvatarSkeleton& k, const figure::Vertex& v, Posed& vertex) {
      const auto bind = vec (v.position);
      auto normal = direction_value (vertex.normal);
      if (bind[0] > -.04f || bind[1] >= 1.57f)
        return;
      const auto length = 1.57f - bind[1];
      const auto t = std::clamp (length / .22f, 0.f, 1.f);
      auto delta = displacement_value (k.hair_trail) * .44f;
      const auto& face = direction_value (k.chest_forward);
      delta -= face * std::min (0.f, dot (face, delta) + .008f);
      vertex.point += displacement (delta * (t * t * (3.f - 2.f * t)));
      vertex.normal = unit_direction (
        normal + direction_value (k.chest_up) *
                   (dot (normal, delta) * 6.f * t * (1.f - t) / .22f));
    }
  }

  namespace {
    enum Part { Legs, Feet, Arms, Grip, Shirt, Accessory, Collar, Neck, Smile };

    Model load (const model_mesh::Mesh& whole,
                Pieces parts,
                std::span<const char* const> names,
                std::span<const render::SurfaceDetail> surfaces,
                DisplayColor jersey) {
      const auto skin = std::ranges::find (names, std::string_view ("skin"));
      if (skin == names.end ())
        throw std::runtime_error ("missing complexion in figure palette");
      Model result { parts, names, surfaces,
                     {},    {},    std::size_t (skin - names.begin ()) };
      rig::read (result.mesh, whole, names, surfaces, 0, whole.vertex_count);
      std::size_t point = 0, tri = 0;
      for (const auto* part : parts) {
        if (!part || point != part->first_vertex || tri != part->first_triangle)
          throw std::runtime_error ("gardener mesh parts out of order");
        point += part->vertex_count;
        tri += part->triangle_count;
      }
      if (point != result.mesh.vertices.size () ||
          tri != result.mesh.triangles.size ())
        throw std::runtime_error ("gardener mesh parts disagree with body");
      result.casual = result.mesh.colours;
      for (std::size_t i = 0; i < names.size (); ++i) {
        const std::string_view name = names[i];
        if (name == "jersey")
          result.casual[i] = jersey;
        else if (name == "jersey_edge" || name == "jersey_dark")
          result.casual[i] =
            mix_display (jersey, { .15f, .12f, .14f }, .3f * blend_weight[one]);
      }
      return result;
    }
  }

  const Model& model_for (Portrait portrait) {
    if (portrait == Portrait::Cecilia) {
      using namespace cecilia_model;
      static const auto cecilia =
        load (body, parts, palette_names, surfaces, { .88f, .50f, .56f });
      return cecilia;
    }
    if (portrait == Portrait::Marcel) {
      using namespace marcel_model;
      static const auto marcel =
        load (body, parts, palette_names, surfaces, { .64f, .29f, .18f });
      return marcel;
    }
    if (portrait == Portrait::MBrock) {
      using namespace mbrock_model;
      static const auto mbrock =
        load (body, parts, palette_names, surfaces, { .24f, .46f, .37f });
      return mbrock;
    }
    using namespace gardener_model;
    static const auto ieva =
      load (body, parts, palette_names, surfaces, { .24f, .42f, .32f });
    return ieva;
  }

  Pieces pieces (const AvatarSkeleton& k,
                 bool headless,
                 const AvatarCustomization& style) {
    auto parts = model_for (style.portrait).parts;
    if (k.skis || k.skates)
      parts[Feet] = nullptr;
    if (style.day_off)
      parts[Accessory] = nullptr;
    if (headless || k.full_face_helmet)
      std::fill (
        parts.begin () + (headless ? Collar : Smile), parts.end (), nullptr);
    return parts;
  }

  const figure::rig::Body& mesh () {
    return model_for (Portrait::Ieva).mesh;
  }

  std::span<const figure::Vertex> vertices () {
    return mesh ().vertices;
  }
  std::span<const figure::Triangle> triangles () {
    return mesh ().triangles;
  }

  std::span<const Posed>
  deform (const AvatarSkeleton& k, const Pieces& parts, Portrait portrait) {
    const auto& cut = model_for (portrait);
    const auto& body = cut.mesh;
    const Joints joints (k);
    const rig::ChestWall ribs (k.body);
    const Skirt skirt (k);
    static thread_local std::vector<Posed> posed;
    posed.resize (body.vertices.size ());
    const auto breath = k.body.active && !k.body.held
                          ? (.12f * k.body.inhale + .16f * k.body.gasp)
                          : blend_weight_t {};
    const auto open = std::max (k.mouth_open, breath);
    for (const auto* part : parts) {
      if (!part)
        continue;
      const auto end = part->first_vertex + part->vertex_count;
      for (auto i = part->first_vertex; i < end; ++i) {
        const auto& v = body.vertices[i];
        const auto bind = vec (v.position);
        auto p = bind;
        auto n = vec (v.normal);
        if (part == cut.parts[Grip] || part == cut.parts[Smile]) {
          const auto amount =
            part == cut.parts[Grip]
              ? 1.f - k.relax[bind[0] > 0.f].numerical_value_in (one)
              : open.numerical_value_in (one);
          const auto t = std::clamp (amount, 0.f, 1.f);
          const auto& key = body.shapes[i];
          p += vec (key.position) * t;
          n += vec (key.normal) * t;
        }
        const bool sleeve =
          part == cut.parts[Arms] && bind[1] > 1.22f &&
          cut.surfaces[body.paint_ids[i]] != render::SurfaceDetail::Skin;
        if (k.body.active &&
            (part == cut.parts[Shirt] || part == cut.parts[Collar] ||
             part == cut.parts[Accessory] || sleeve)) {
          auto at = position (p);
          auto normal = unit_direction (n);
          ribs.expand (at, normal);
          p = position_value (at);
          n = direction_value (normal);
        }
        Posed vertex { displacement (p), unit_direction (n) };
        if (part == &model::legs && bind[1] > .745f)
          skirt.tuck (joints.motion, v, vertex);
        else if (part == &model::dress && bind[1] < 1.032f) {
          if (bind[1] > .96f)
            joints.apply (v, vertex);
          skirt.drape (joints.motion, v, vertex);
        } else
          joints.apply (v, vertex);

        if (part == &model::hair)
          swing (k, v, vertex);
        else if (sleeve) {
          const int arm = bind[0] > 0.f;
          const auto root =
            quantity_cast<isq::displacement> (k.shoulder[arm] - k.pelvis);
          const auto down = direction_of (
            quantity_cast<isq::displacement> (k.elbow[arm] - k.shoulder[arm]));
          p = displacement_value (vertex.point);
          n = direction_value (vertex.normal);
          // Keep the entire cuff around the upper arm as the elbows
          // reach the bars. Blend back to the shoulder weights at the
          // yoke, where the inseam crosses onto the chest.
          const auto& upper = joints.motion[figure::upper_arm + arm];
          const auto grip = smoothstep (1.464f, 1.402f, bind[1]);
          p += (upper.apply (bind) - p) * grip;
          n += (upper.turn (vec (v.normal)) - n) * grip;
          rig::loose_edge (p,
                           n,
                           root,
                           down,
                           .5f * k.sleeve_sway[arm],
                           std::clamp ((1.42f - bind[1]) / .15f, 0.f, 1.f) *
                             proportion[one],
                           .15f * u::m);
          vertex = { displacement (p), unit_direction (n) };
        }
        n = direction_value (vertex.normal);
        vertex.normal = unit_direction (length2 (n) > 1e-10f ? normalized (n)
                                                             : vec (v.normal));
        posed[i] = vertex;
      }
    }
    return posed;
  }

  void skin (const AvatarSkeleton& k,
             std::vector<position_t>& points,
             std::vector<direction_t>& normals) {
    const auto posed = deform (k, pieces ({}, false));
    points.resize (posed.size ());
    normals.resize (posed.size ());
    for (std::size_t i = 0; i < posed.size (); ++i) {
      points[i] =
        k.pelvis + quantity_cast<isq::position_vector> (posed[i].point);
      normals[i] = posed[i].normal;
    }
  }
}
