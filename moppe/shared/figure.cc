#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/cecilia_model.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/figure_detail.hh>
#include <moppe/shared/figure_rig.hh>
#include <moppe/shared/gardener.hh>
#include <moppe/shared/gardener_model.hh>
#include <moppe/shared/garments.hh>
#include <moppe/shared/hiker_model.hh>
#include <moppe/shared/marcel_model.hh>
#include <moppe/shared/mbrock_model.hh>
#include <moppe/shared/model_bundle.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace moppe::game::figure {
  namespace {
    // Contiguous keyed runs in the same order as the base mesh.
    constexpr auto shape_begin = hiker_model::lids.first_vertex;
    constexpr auto shape_end =
      hiker_model::goatee.first_vertex + hiker_model::goatee.vertex_count;

    using rig::ChestWall;
    using rig::loose_edge;
    using rig::motion;
    using rig::Motion;
    using rig::vec;

    struct LoadedHiker : rig::Body {
      std::vector<std::uint16_t> eye_slots;
      std::vector<std::uint16_t> eye_corners;
      std::vector<std::uint8_t> skate_paints;
      std::vector<std::uint8_t> contacts;
    };

    template <typename BundleType>
    BundleType read_figure_bundle (std::string_view model,
                                   std::string_view domain) {
      const std::string relative = "data/models/" + std::string (model) + "/" +
                                   std::string (domain) + ".arrows";
      const std::string path = platform::asset_path (relative);
      std::ifstream input (path, std::ios::binary);
      if (!input)
        throw std::runtime_error ("could not open figure bundle: " + path);
      std::optional<BundleType> loaded =
        spatial::read_bundle<BundleType> (input);
      if (!loaded)
        throw std::runtime_error ("invalid figure bundle: " + path);
      return std::move (*loaded);
    }

    // A wash of colour in bind space. Let the triangle interpolate
    // it across the cheekbones. Multiplying the chosen swatch keeps
    // this independent of complexion and hair colour.
    DisplayColor
    tint (const Vertex& v, std::string_view paint, blend_weight_t ridge) {
      const auto [x, y, z] = v.position;
      constexpr DisplayColor white { 1.f, 1.f, 1.f };
      // Light from the sky reaches the high planes of the collar,
      // rolled sleeves and cheekbones. Keep the warm reflected shade
      // under the jaw and in the eye sockets even in diffuse light.
      // All of this is baked once for each rest vertex at load time.
      const auto down = std::clamp (-v.normal[1], 0.f, 1.f);
      // The upper lid shades the iris. Keep a lighter crescent below
      // the pupil and soften the whites where they meet the tear ducts.
      if (paint == "iris" ||
          (paint == "ivory" && z > .09f && std::abs (y - 1.693f) < .009f)) {
        const auto lid = smoothstep (1.689f, 1.697f, y);
        if (paint == "iris")
          return mix_display ({ 1.48f, 1.43f, 1.32f },
                              { .59f, .61f, .66f },
                              lid * blend_weight[one]);
        const auto corner =
          smoothstep (.005f, .013f, std::abs (std::abs (x) - .031f));
        return mix_display (white,
                            { .79f, .59f, .56f },
                            std::max (corner, lid) * blend_weight[one]);
      }
      if (paint == "skin") {
        const auto falloff = [] (float a) { return a * a; };
        const auto face =
          smoothstep (.026f, .092f, z) * smoothstep (1.57f, 1.61f, y);
        const auto cheeks =
          face * std::exp (-falloff ((std::abs (x) - .047f) / .028f) -
                           falloff ((y - 1.662f) / .020f));
        const auto nose = face * std::exp (-falloff (x / .016f) -
                                           falloff ((y - 1.656f) / .014f));
        const auto socket =
          face * std::exp (-falloff ((std::abs (x) - .034f) / .024f) -
                           falloff ((y - 1.696f) / .013f));
        const auto neck =
          std::exp (-falloff ((y - 1.567f) / .056f) - falloff (x / .084f));
        const auto warmth =
          std::max ({ .76f * cheeks,
                      .58f * nose,
                      .51f * std::exp (-falloff ((y - .51f) / .064f)),
                      .42f * std::exp (-falloff ((y - 1.17f) / .056f)) });
        const auto warm = mix_display ({ 1.015f, .963f, .89f },
                                       { 1.08f, .81f, .75f },
                                       warmth * blend_weight[one]);
        const auto shade =
          std::max ({ .71f * socket, .30f * neck, .34f * down });
        return mix_display (
          warm, { .69f, .46f, .39f }, shade * blend_weight[one]);
      }
      if (paint == "hair" || paint == "hair_light" || paint == "stubble" ||
          paint == "beard_highlight") {
        const auto sun =
          std::clamp ((y - 1.57f) / .16f - .35f * down, 0.f, 1.f) *
          blend_weight[one];
        return mix_display ({ .93f, .87f, .80f }, { 1.10f, 1.07f, 1.f }, sun);
      }
      // Bleached fold crests and rubbed edges follow the rest mesh,
      // so wear stays attached even when a sleeve or strap twists.
      const auto wear = ridge.numerical_value_in (one);
      if (paint == "jacket" || paint == "denim" || paint == "cap" ||
          paint == "pack" || paint == "pack_dark" || paint == "bedroll" ||
          paint == "strap" || paint == "jacket_dark" || paint == "denim_dark") {
        const auto exposed = std::max (0.f, v.normal[1]);
        const auto faded =
          mix_display (white,
                       { 1.26f, 1.21f, 1.16f },
                       (.73f * wear + .27f * exposed) * blend_weight[one]);
        return mix_display (
          faded, { .67f, .68f, .78f }, down * blend_weight[one]);
      }
      if ((paint == "leather" || paint == "welt" || paint == "sole") &&
          y < .22f) {
        const auto toe = smoothstep (.10f, .18f, z);
        const auto scuff = std::max (.84f * wear, .56f * toe);
        const auto rubbed = mix_display (
          white, { 1.39f, 1.46f, 1.53f }, scuff * blend_weight[one]);
        const auto soil =
          1.f - smoothstep (
                  .025f, .105f + .012f * std::sin (x * 147.f + z * 85.f), y);
        return mix_display (
          rubbed, { .68f, .61f, .52f }, soil * blend_weight[one]);
      }
      return white;
    }

  }

  void rig::read (Body& out,
                  const model_mesh::Mesh& body,
                  std::span<const char* const> names,
                  std::span<const render::SurfaceDetail> types,
                  std::size_t first_key,
                  std::size_t end_key) {
    const bool hiker = body.model == hiker_model::body.model;
    const auto verts =
      read_figure_bundle<model_mesh::VertexBundle> (body.model, "vertices");
    const auto tris =
      read_figure_bundle<model_mesh::TriangleBundle> (body.model, "triangles");
    const auto paints =
      read_figure_bundle<model_mesh::PaintBundle> (body.model, "paints");
    const auto skins =
      read_figure_bundle<model_mesh::SkinBundle> (body.model, "skin");
    if (skins.size () != verts.size ())
      throw std::runtime_error ("figure skin domain disagrees with vertices");
    if (paints.size () != names.size () || types.size () != names.size ())
      throw std::runtime_error (
        "figure paint count disagrees with palette names");

    if (verts.size () != body.vertex_count ||
        tris.size () != body.triangle_count)
      throw std::runtime_error ("figure bundle disagrees with model");
    const auto& ao = spatial::get<model_mesh::ambient_occlusion> (verts);
    out.paint_ids.resize (verts.size ());
    out.occlusion.reserve (verts.size ());
    const auto& positions = spatial::get<model_mesh::vertex_position> (verts);
    const auto& normals = spatial::get<model_mesh::vertex_normal> (verts);
    const auto& b0 = spatial::get<model_mesh::bone_index_0> (skins);
    const auto& b1 = spatial::get<model_mesh::bone_index_1> (skins);
    const auto& b2 = spatial::get<model_mesh::bone_index_2> (skins);
    const auto& b3 = spatial::get<model_mesh::bone_index_3> (skins);
    const auto& w0 = spatial::get<model_mesh::bone_weight_0> (skins);
    const auto& w1 = spatial::get<model_mesh::bone_weight_1> (skins);
    const auto& w2 = spatial::get<model_mesh::bone_weight_2> (skins);
    const auto& w3 = spatial::get<model_mesh::bone_weight_3> (skins);
    out.vertices.resize (verts.size ());
    for (std::size_t i = 0; i < verts.size (); ++i) {
      const auto& p = positions[i].numerical_value_ref_in (u::m);
      const auto& n = normals[i].numerical_value_ref_in (one);
      out.occlusion.push_back (
        render::PackedRgba8::quantize (1 - ao[i].numerical_value_in (one)));
      Vertex& v = out.vertices[i];
      v.position = { p[0], p[1], p[2] };
      v.normal = { n[0], n[1], n[2] };
      v.bone[0] = b0[i].numerical_value_in (one);
      v.bone[1] = b1[i].numerical_value_in (one);
      v.bone[2] = b2[i].numerical_value_in (one);
      v.bone[3] = b3[i].numerical_value_in (one);
      for (const std::uint8_t b : v.bone)
        if (b >= bone_count)
          throw std::out_of_range ("figure vertex bone index out of range");
      v.weight[0] = w0[i].numerical_value_in (one);
      v.weight[1] = w1[i].numerical_value_in (one);
      v.weight[2] = w2[i].numerical_value_in (one);
      v.weight[3] = w3[i].numerical_value_in (one);
    }

    // Store offsets from the original mesh. Adding them to a fitted
    // face keeps its chosen jaw width as the mouth opens.
    const auto shapes =
      read_figure_bundle<model_mesh::VertexBundle> (body.model, "shapes");
    if (end_key > verts.size () || first_key > end_key ||
        shapes.size () != end_key - first_key)
      throw std::runtime_error ("figure shape key size disagrees with model");
    const auto& points = spatial::get<model_mesh::vertex_position> (shapes);
    const auto& dirs = spatial::get<model_mesh::vertex_normal> (shapes);
    out.shapes.resize (shapes.size ());
    for (std::size_t i = 0; i < shapes.size (); ++i) {
      const auto& p = points[i].numerical_value_ref_in (u::m);
      const auto& n = dirs[i].numerical_value_ref_in (one);
      const auto& rest = out.vertices[first_key + i];
      for (int d = 0; d < 3; ++d) {
        out.shapes[i].position[d] = p[d] - rest.position[d];
        out.shapes[i].normal[d] = n[d] - rest.normal[d];
      }
    }

    const auto& ca = spatial::get<model_mesh::corner_a> (tris);
    const auto& cb = spatial::get<model_mesh::corner_b> (tris);
    const auto& cc = spatial::get<model_mesh::corner_c> (tris);
    const auto& pi = spatial::get<model_mesh::paint_index> (tris);
    out.triangles.resize (tris.size ());
    out.corners.reserve (tris.size () * 3);
    for (std::size_t i = 0; i < tris.size (); ++i) {
      Triangle& t = out.triangles[i];
      t.vertex[0] = ca[i].numerical_value_in (one);
      t.vertex[1] = cb[i].numerical_value_in (one);
      t.vertex[2] = cc[i].numerical_value_in (one);
      t.colour = pi[i].numerical_value_in (one);
      for (const std::uint16_t vi : t.vertex)
        if (vi >= out.vertices.size ())
          throw std::out_of_range ("figure triangle vertex out of range");
      if (t.colour >= paints.size ())
        throw std::out_of_range ("figure triangle paint out of range");
      for (const std::uint16_t vi : t.vertex) {
        out.paint_ids[vi] = t.colour;
        out.corners.push_back (vi);
      }
    }

    const auto optics =
      read_figure_bundle<model_mesh::OpticalBundle> (body.model, "optics");
    if (optics.size () != verts.size ())
      throw std::runtime_error ("figure optics disagree with vertices");
    const auto& thickness = spatial::get<model_mesh::skin_thickness> (optics);
    const auto& gap = spatial::get<model_mesh::fibre_clearance> (optics);
    // Signed bend across each edge. Only outward bends catch wear.
    std::vector<blend_weight_t> ridges;
    if (hiker) {
      ridges.resize (verts.size ());
      for (const auto& t : out.triangles) {
        for (int j = 0; j < 3; ++j) {
          const auto a = t.vertex[j], b = t.vertex[(j + 1) % 3];
          const auto edge = positions[b].numerical_value_ref_in (u::m) -
                            positions[a].numerical_value_ref_in (u::m);
          const auto turn = normals[b].numerical_value_ref_in (one) -
                            normals[a].numerical_value_ref_in (one);
          const auto bend =
            dot (edge, turn) / std::sqrt (dot (edge, edge) + .000004f);
          const auto crest = smoothstep (.16f, 1.1f, bend) * blend_weight[one];
          ridges[a] = std::max (ridges[a], crest);
          ridges[b] = std::max (ridges[b], crest);
        }
      }
    }
    out.tints.reserve (verts.size ());
    out.detail.reserve (verts.size ());
    for (std::size_t i = 0; i < verts.size (); ++i) {
      const auto name = names[out.paint_ids[i]];
      out.tints.push_back (hiker ? tint (out.vertices[i], name, ridges[i])
                                 : DisplayColor (1.f, 1.f, 1.f));
      const auto kind = types[out.paint_ids[i]];
      auto patch = detail_at (out.vertices[i], kind);
      if (kind == render::SurfaceDetail::Skin) {
        // A stylised attenuation length. Store transmittance in
        // the dielectric's unused metallic byte. Interpolation
        // preserves fine, thin regions next to opaque ones.
        const meters_t path = thickness[i];
        patch.transmission = render::PackedRgba8::quantize (
          std::exp (-scalar_value (path / (.0053f * u::m))));
        const auto& p = out.vertices[i].position;
        const auto centre = 1.f - smoothstep (.012f, .040f, std::abs (p[0]));
        const auto face =
          smoothstep (.054f, .103f, p[2]) * smoothstep (1.607f, 1.647f, p[1]);
        patch.oil =
          render::PackedRgba8::quantize (face * (.07f + .12f * centre));
      } else if (kind == render::SurfaceDetail::Hair) {
        const bool brow = hiker && i >= hiker_model::expression.first_vertex &&
                          i < hiker_model::jaw.first_vertex;
        const bool whisker = hiker && i >= hiker_model::beard.first_vertex &&
                             i < hiker_model::cap.first_vertex;
        // One to five millimetres of wisps over the cheeks.
        // Tint against the current complexion, never a fixed hue.
        const auto depth = gap[i].numerical_value_in (u::m);
        const auto here = 1.f - smoothstep (.00025f, .0056f, depth);
        patch.root = (here * (whisker ? .46f
                              : brow  ? .29f
                                      : .14f)) *
                     blend_weight[one];
      }
      out.detail.push_back (patch);
    }

    // A non-negative wear sample marks an authored metric chart,
    // e.g. V runs from the root of a lock to its tip. The wear
    // effect itself belongs to the boat's plywood, not the hiker.
    if (body.has_film) {
      const auto film =
        read_figure_bundle<model_mesh::FilmBundle> (body.model, "film");
      if (film.size () != verts.size ())
        throw std::runtime_error ("figure chart size disagrees with model");
      const auto& chart = spatial::get<model_mesh::film_coordinates> (film);
      const auto& wear = spatial::get<model_mesh::surface_wear> (film);
      for (std::size_t i = 0; i < verts.size (); ++i) {
        if (wear[i].numerical_value_in (one) < 0.f)
          continue;
        const auto& uv = chart[i].numerical_value_ref_in (u::m);
        const auto kind = types[out.paint_ids[i]];
        const auto period = render::surface_period (kind);
        out.detail[i].u = uv[0] * u::m / period;
        out.detail[i].v = uv[1] * u::m / period;
      }
    }

    const auto& rgb_col = spatial::get<model_mesh::paint_colour> (paints);
    out.colours.resize (paints.size ());
    for (std::size_t i = 0; i < paints.size (); ++i) {
      const auto& rgb = rgb_col[i].numerical_value_ref_in (one);
      out.colours[i] = DisplayColor (rgb[0], rgb[1], rgb[2]);
      out.coat_roughness.push_back (
        render::PackedRgba8::quantize (
          spatial::get<model_mesh::paint_coat_roughness> (paints)[i]
            .numerical_value_in (one)) &
        254);
      out.finishes.push_back (render::Surface::of (
        spatial::get<model_mesh::paint_metallic> (paints)[i]
          .numerical_value_in (one),
        spatial::get<model_mesh::paint_roughness> (paints)[i]
          .numerical_value_in (one),
        spatial::get<model_mesh::paint_coat> (paints)[i].numerical_value_in (
          one),
        spatial::get<model_mesh::paint_sheen> (paints)[i].numerical_value_in (
          one)));
    }
  }

  namespace {
    const LoadedHiker& loaded_hiker () {
      static const LoadedHiker mesh = [] {
        LoadedHiker out;
        rig::read (out,
                   hiker_model::body,
                   hiker_model::palette_names,
                   hiker_model::surfaces,
                   shape_begin,
                   shape_end);
        const auto mask = read_figure_bundle<model_mesh::ContactBundle> (
          hiker_model::body.model, "contact");
        std::size_t count = 0;
        for (const auto& layer : hiker_model::contacts)
          count += layer.receiver->vertex_count;
        if (mask.size () != count)
          throw std::runtime_error ("hiker contact runs disagree with model");
        out.contacts.reserve (count);
        const auto& shade = spatial::get<model_mesh::ambient_occlusion> (mask);
        for (std::size_t i = 0; i < count; ++i)
          out.contacts.push_back (render::PackedRgba8::quantize (
            1.f - shade[i].numerical_value_in (one)));
        // A second immutable index buffer for first person. Nothing
        // between the boots and fingers in the exported mesh (including
        // the entire face) has to cross the bus to show a pair of hands.
        // Shoes, runners and skis are mutually exclusive. They can all
        // start at the same slot. A change of shoes resets motion history.
        namespace model = hiker_model;
        out.eye_slots.resize (out.vertices.size ());
        const auto place = [&] (const model_mesh::Mesh& part, unsigned start) {
          for (auto v = 0u; v < part.vertex_count; ++v)
            out.eye_slots[part.first_vertex + v] =
              static_cast<std::uint16_t> (start + v);
          return start + part.vertex_count;
        };
        auto next = place (model::arms, 0);
        next = place (model::legs, next);
        next = place (model::fingers, next);
        next = std::max ({ place (model::boots, next),
                           place (model::skates, next),
                           place (model::skis, next) });
        next = place (model::pack, next);
        place (model::tabs, next);
        out.eye_corners.reserve (out.corners.size ());
        for (const auto i : out.corners)
          out.eye_corners.push_back (out.eye_slots[i]);

        // The close-fitting underlayer shares the limbs' geometry and
        // bends. Swap their material without changing the face, neck,
        // wristwatch or the colours chosen in the wardrobe.
        out.skate_paints = out.paint_ids;
        const auto& names = hiker_model::palette_names;
        const auto wool =
          std::ranges::find (names, std::string_view ("merino"));
        if (wool != names.end ()) {
          for (const auto& part :
               { hiker_model::arms, hiker_model::legs, hiker_model::fingers }) {
            for (auto& id : std::span (out.skate_paints)
                              .subspan (part.first_vertex, part.vertex_count))
              if (std::string_view (names[id]) == "skin")
                id = static_cast<std::uint8_t> (wool - names.begin ());
          }
        }

        return out;
      }();
      return mesh;
    }

    std::array<float, 3> arr (const Vec3& v) {
      return { v[0], v[1], v[2] };
    }

    // Grip and rest are two keys of the same hand. Interpolating points
    // directly loses as much as 25 mm of finger length around half grip.
    // Instead build a third key halfway through each joint's rotation.
    // The correction to the straight chord is a parabola, zero at both
    // ends. All lengths are evaluated once, in the bind mesh's frame.
    constexpr int nail_start = 8 * 8 * 8;
    constexpr int thumb_start = nail_start + 10 * 15;
    struct Curl {
      displacement_t lift {};
      displacement_t straight {};
      control_signal_t follow {};
      blend_weight_t round_grip {};
      int section = -1;
      std::uint8_t finger = 0; // 0 index, 1 middle, 2 ring, 3 pinky, 4 thumb
    };

    auto finger_arcs (const LoadedHiker& mesh) {
      // tools/figure/build.py::digit exports octagonal sections in
      // left/right pairs, then the nail plates, then the two thumbs.
      constexpr auto fingers = hiker_model::fingers;
      static_assert (thumb_start + 2 * 7 * 8 == fingers.vertex_count);
      std::array<Curl, fingers.vertex_count> arcs {};
      // Restore the mean endpoint length along the blended direction.
      const auto bow = [] (const displacement_t& a, const displacement_t& b) {
        const auto half = (a + b) * .5f;
        const meters_t size = half.magnitude ();
        return size > 1e-7f * u::m
                 ? half * (scalar_value ((a.magnitude () + b.magnitude ()) *
                                         .5f / size) -
                           1.f)
                 : displacement_t {};
      };
      for (int digit = 0; digit < 10; ++digit) {
        const int start =
          digit < 8 ? digit * 64 : thumb_start + (digit - 8) * 56;
        const int rings = digit < 8 ? 8 : 7;
        // The small fingers close first, then the index and thumb.
        constexpr std::array cascade { -.17f, -.02f, .11f, .23f, -.12f };
        const auto follow = cascade[digit / 2] * control_signal[one];
        // Stop at the vessel wall. The shorter fingers need less
        // flexion than the index to close around the same radius.
        constexpr std::array grasp { .47f, .37f, .45f,  .30f, .37f,
                                     .22f, .15f, .025f, 0.f,  0.f };
        const auto round_grip = grasp[digit] * blend_weight[one];
        displacement_t shift {}, prev {}, closed_prev {}, knuckle {};
        meters_t arc_len {};
        const auto& hand_rest = hiker_model::rest_frames[hand + (digit % 2)];
        const direction_t along_dir = unit_direction (vec (hand_rest.y));
        const direction_t across_dir = unit_direction (vec (hand_rest.x));
        for (int j = 0; j < rings; ++j) {
          const int first = start + 8 * j;
          displacement_t open {}, closed {};
          std::array<displacement_t, 8> a, b;
          for (int p = 0; p < 8; ++p) {
            const auto v = fingers.first_vertex + first + p;
            a[p] = displacement (vec (mesh.vertices[v].position));
            b[p] =
              a[p] + displacement (vec (mesh.shapes[v - shape_begin].position));
            open += a[p] * .125f;
            closed += b[p] * .125f;
          }
          if (j > 0)
            shift += bow (open - prev, closed - closed_prev);
          if (j == 1)
            knuckle = open;
          displacement_t straight_shift {};
          if (digit < 2 && j >= 2) {
            arc_len += (open - prev).magnitude ();
            const displacement_t delta = open - knuckle;
            const meters_t lateral =
              dot (displacement_value (delta), direction_value (across_dir)) *
              u::m;
            const displacement_t extended = knuckle +
                                            along (along_dir, arc_len) +
                                            along (across_dir, lateral);
            straight_shift = extended - open;
          }
          prev = open;
          closed_prev = closed;
          // Carry thickness with the knuckle. Reconstruct the diagonal
          // corners from the two axes so the section stays elliptical.
          std::array<displacement_t, 8> radial;
          for (int p = 0; p < 8; p += 2)
            radial[p] = bow (a[p] - open, b[p] - closed);
          for (int p = 1; p < 8; p += 2)
            radial[p] = (radial[p - 1] + radial[(p + 1) % 8]) * .70710678f;
          for (int p = 0; p < 8; ++p)
            arcs[first + p] = { shift + radial[p],
                                straight_shift,
                                follow,
                                round_grip,
                                digit < 8 ? -1 : j,
                                static_cast<std::uint8_t> (digit / 2) };
        }
        // Nails follow the same three distal rings as in digit.nail.
        constexpr std::array row { .22f, .54f, 1.f, 1.45f, 1.65f };
        constexpr std::array width { .39f, .72f, .77f, .70f, .35f };
        for (int j = 0; j < 5; ++j) {
          const int k = static_cast<int> (row[j]);
          const int edge = start + 8 * (rings - 3 + k) + (digit % 2 ? 6 : 2);
          const auto lift = [&] (int p) {
            const auto& a = arcs[edge + p].lift;
            return a + (arcs[edge + p + 8].lift - a) * (row[j] - k);
          };
          const displacement_t nail_straight =
            arcs[edge].straight +
            (arcs[edge + 8].straight - arcs[edge].straight) * (row[j] - k);
          const auto centre = lift (0);
          for (int p = -1; p <= 1; ++p)
            arcs[nail_start + digit * 15 + j * 3 + 1 + p] = {
              centre + (lift (p) - centre) * width[j],
              nail_straight,
              follow,
              round_grip,
              digit < 8 ? -1 : 4 + static_cast<int> (row[j] + .5f),
              static_cast<std::uint8_t> (digit / 2)
            };
        }
      }
      return arcs;
    }

    // The frame at `origin` whose y runs along `axis` and whose z leans
    // toward `reference`, as the rig's bones are rolled.
    Frame
    frame (const position_t& origin, const Vec3& axis, const Vec3& reference) {
      Vec3 y = axis;
      if (length2 (y) < 1e-12f)
        y = Vec3 (0, 1, 0);
      normalize (y);
      Vec3 z = reference - y * dot (reference, y);
      if (length2 (z) < 1e-8f) {
        // The reference lies along the bone; any square direction will do.
        z = std::abs (y[1]) < 0.9f ? cross (y, Vec3 (0, 1, 0))
                                   : cross (y, Vec3 (1, 0, 0));
      }
      normalize (z);
      return {
        arr (position_value (origin)), arr (cross (y, z)), arr (y), arr (z)
      };
    }

  }

  std::array<Frame, bone_count> pose (const AvatarSkeleton& k) {
    // The way from one joint to the next, in the rig's metres.
    const auto bone = [] (const position_t& from, const position_t& to) {
      return (to - from).numerical_value_in (si::metre);
    };
    std::array<Frame, bone_count> f;
    f[pelvis] =
      frame (k.pelvis, bone (k.pelvis, k.waist), direction_value (k.forward));
    f[spine] = frame (
      k.waist, bone (k.waist, k.chest), direction_value (k.chest_forward));
    f[chest] = frame (
      k.chest, bone (k.chest, k.neck), direction_value (k.chest_forward));
    f[head] = frame (
      k.neck, direction_value (k.head_up), direction_value (k.head_forward));
    const Vec3 chest_right =
      cross (direction_value (k.chest_up), direction_value (k.chest_forward));
    const Vec3& right = direction_value (k.right);
    for (int i = 0; i < 2; ++i) {
      f[thigh + i] = frame (k.hip[i], bone (k.hip[i], k.knee[i]), right);
      f[shin + i] = frame (k.knee[i], bone (k.knee[i], k.ankle[i]), right);
      // The foot runs heel to toe and is rolled to its instep.
      const Vec3& heel = position_value (k.heel[i]);
      const Vec3& toe = position_value (k.toe[i]);
      const Vec3 mid = (heel + toe) * 0.5f;
      f[foot + i] =
        frame (k.ankle[i], toe - heel, position_value (k.ankle[i]) - mid);
      f[upper_arm + i] =
        frame (k.shoulder[i], bone (k.shoulder[i], k.elbow[i]), chest_right);
      f[forearm + i] =
        frame (k.elbow[i], bone (k.elbow[i], k.wrist[i]), chest_right);
      f[hand + i] =
        k.hand[i]
          ? frame (k.wrist[i],
                   direction_value (k.hand[i]->fingers),
                   direction_value (k.hand[i]->knuckles) * (i ? 1 : -1))
          : frame (k.wrist[i], bone (k.elbow[i], k.wrist[i]), chest_right);
    }
    return f;
  }

  std::span<const Frame, bone_count> rest () noexcept {
    return hiker_model::rest_frames;
  }

  std::span<const DisplayColor> colours () {
    return loaded_hiker ().colours;
  }

  std::span<const char* const> colour_names () noexcept {
    return hiker_model::palette_names;
  }

  std::span<const Vertex> vertices () {
    return loaded_hiker ().vertices;
  }

  std::span<const Triangle> triangles () {
    return loaded_hiker ().triangles;
  }

  namespace {
    // Radial changes in bind space. Alter the cloth and its trim together,
    // tapering to zero at the collar, wrists and boots. All builds share
    // the same joint centres and reach. Cache the result across players.
    std::vector<Vertex> tailor (Physique build) {
      namespace model = hiker_model;
      const auto original = vertices ();
      std::vector<Vertex> cut (original.begin (), original.end ());
      const bool stout = build == Physique::Stocky;
      const bool lean = build == Physique::Lean;
      for (std::size_t i = 0; i < model::cap.first_vertex; ++i) {
        auto& v = cut[i];
        auto& [x, y, z] = v.position;
        constexpr auto factor = scale_factor[one];
        const auto ramp = [height = y * u::m, factor] (meters_t from,
                                                       meters_t to) {
          return std::clamp (
                   ((height - from) / (to - from)).numerical_value_in (one),
                   0.0f,
                   1.0f) *
                 factor;
        };
        const int side = x < 0 ? -1 : 1;
        scale_factor_t width = 1.0f * factor, depth = width;
        if (i < model::arms.first_vertex) {
          const scale_factor_t torso = ramp (1.55f * u::m, 1.46f * u::m);
          width += torso * (lean ? -.105f : stout ? .06f : .095f);
          depth += torso * (lean ? -.16f : stout ? .11f : .14f);
          if (stout) {
            const scale_factor_t belt =
              ramp (.90f * u::m, 1.04f * u::m) *
              ramp (1.39f * u::m, 1.10f * u::m).numerical_value_in (one);
            width += .17f * belt;
            depth += .25f * belt;
            z += .032f * belt.numerical_value_in (one);
          }
          x *= width.numerical_value_in (one);
          z *= depth.numerical_value_in (one);
        } else if (i < model::legs.first_vertex) {
          const scale_factor_t taper = ramp (.99f * u::m, 1.23f * u::m);
          const meters_t axis = side * (.22f + .12f * (1.46f - y)) * u::m;
          width += taper * (lean ? -.16f : stout ? .12f : .20f);
          depth = width;
          x = meters_value (axis) +
              (x - meters_value (axis)) * width.numerical_value_in (one) +
              side * taper.numerical_value_in (one) * (lean ? -.012f : .013f);
          z *= depth.numerical_value_in (one);
        } else if (i < model::pack.first_vertex) {
          const scale_factor_t mass =
            ramp (.25f * u::m, .34f * u::m) * (lean    ? -.12f
                                               : stout ? .105f
                                                       : .07f);
          width += mass;
          depth = width;
          x = x * width.numerical_value_in (one) -
              side * .10f * mass.numerical_value_in (one) *
                ramp (.92f * u::m, .79f * u::m).numerical_value_in (one);
          z *= depth.numerical_value_in (one);
        } else if (i < model::face.first_vertex) {
          z += lean ? .018f : -.017f;
        } else {
          // Carry the cheek and jaw into the beard, keeping the
          // temples fixed so every pair of glasses still fits.
          const scale_factor_t jaw =
            ramp (1.67f * u::m, 1.595f * u::m) *
            ramp (1.5f * u::m, 1.58f * u::m).numerical_value_in (one);
          width += jaw * (lean ? -.084f : stout ? .10f : .07f);
          x *= width.numerical_value_in (one);
        }
        v.normal[0] /= width.numerical_value_in (one);
        v.normal[2] /= depth.numerical_value_in (one);
      }
      return cut;
    }

    std::span<const Vertex> cut_for (Physique build) {
      switch (build) {
      case Physique::Lean: {
        static const auto lean = tailor (Physique::Lean);
        return lean;
      }
      case Physique::Broad: {
        static const auto broad = tailor (Physique::Broad);
        return broad;
      }
      case Physique::Stocky: {
        static const auto stocky = tailor (Physique::Stocky);
        return stocky;
      }
      default:
        return vertices ();
      }
    }

    // Skin and emit exactly the same runs, including the first-person
    // cut. The CPU reference skin() below exercises even hidden pieces.
    auto pieces (const AvatarCustomization& look,
                 bool headless,
                 bool pack,
                 bool skates,
                 bool skis,
                 bool helmet,
                 bool all = false,
                 bool loose = false) {
      namespace model = hiker_model;
      const auto head_piece = [&] (const model_mesh::Mesh& part, bool show) {
        return !headless && !helmet && (show || all) ? &part : nullptr;
      };
      const bool scarf =
        !headless && (look.neckerchief != Neckerchief::None || all);
      // In a seat the near plane passes through the collar and
      // chest, particularly when the driver looks down at the wheel.
      // Keep the entire arms, including the sleeves, and the lap.
      pack = pack && !headless;
      auto visible = std::array {
        headless ? nullptr : &model::clothes,
        pack ? &model::harness : nullptr,
        scarf ? &model::kerchief : nullptr,
        scarf ? &model::tails : nullptr,
        &model::arms,
        &model::legs,
        (!skates && !skis) || all ? &model::boots : nullptr,
        pack || loose ? &model::pack : nullptr,
        pack || loose ? &model::tabs : nullptr,
        head_piece (model::face, true),
        head_piece (model::eyes, true),
        head_piece (model::pupils, true),
        head_piece (model::lids, true),
        &model::fingers,
        head_piece (model::expression, true),
        head_piece (model::jaw, true),
        head_piece (model::beard, look.facial_hair == FacialHair::Beard),
        head_piece (model::moustache, look.facial_hair != FacialHair::Shaven),
        head_piece (model::goatee, look.facial_hair == FacialHair::Goatee),
        head_piece (model::cap, look.hairstyle == HairStyle::Cap),
        head_piece (model::crop, look.hairstyle == HairStyle::Cropped),
        head_piece (model::quiff, look.hairstyle == HairStyle::Swept),
        head_piece (model::bun, look.hairstyle == HairStyle::Tied),
        head_piece (model::long_hair, look.hairstyle == HairStyle::Long),
        !headless && (look.hairstyle == HairStyle::Long || all)
          ? &model::tresses
          : nullptr,
        head_piece (model::frames, look.eyewear != Eyewear::None),
        head_piece (model::lenses, look.eyewear == Eyewear::Shades),
        skates || all ? &model::skates : nullptr,
        skis || all ? &model::skis : nullptr
      };
      // The ski and skate bindings fit the same ankles on both rigs.
      if (look.gardener ())
        for (auto& piece : visible)
          if (piece != &model::skates && piece != &model::skis)
            piece = nullptr;
      return visible;
    }

    // The brass keeper travels with the webbing. The sewn ends on
    // the shoulder and under the arm stay put. Use the same falloff
    // to lift the strap and to let light reach the shirt beneath.
    blend_weight_t strap_flex (const position_t& at) {
      if (z_of (at) <= .06f * u::m)
        return {};
      const auto x = (x_of (at) - .055f * u::m) / (.03125f * u::m);
      const auto y =
        (.16f * u::m - abs (y_of (at) - 1.37f * u::m)) / (.10f * u::m);
      return std::clamp (scalar_value (x), 0.f, 1.f) *
             std::clamp (scalar_value (y), 0.f, 1.f) * blend_weight[one];
    }

    // Visibility through independent layers multiplies. Rebuild from
    // the bare mesh, even for consecutive draws of different outfits
    // using the same motion stream. Only the worn pack casts here.
    void contact_shade (std::span<std::uint8_t> result,
                        const LoadedHiker& mesh,
                        const auto& visible,
                        meters_t pull) {
      namespace model = hiker_model;
      std::ranges::copy (mesh.occlusion, result.begin ());
      std::size_t at = 0;
      const auto shown = [&] (const auto* part) {
        return std::ranges::find (visible, part) != visible.end ();
      };
      const auto lift = smoothstep (0.f, .030f, meters_value (pull));
      for (const auto& layer : model::contacts) {
        const auto start = at;
        at += layer.receiver->vertex_count;
        if (!shown (layer.active) || !shown (layer.receiver))
          continue;
        const bool shifting = lift > 0.f && layer.active == &model::harness &&
                              layer.receiver == &model::clothes;
        auto i = layer.receiver->first_vertex;
        for (auto j = start; j < at; ++j, ++i) {
          unsigned shade = mesh.contacts[j];
          if (!shade)
            continue;
          if (shifting) {
            const auto flex =
              strap_flex (position (vec (mesh.vertices[i].position)));
            shade = static_cast<unsigned> (
              shade * (1.f - .74f * lift * flex.numerical_value_in (one)));
          }
          auto& dark = result[i];
          dark += ((255u - dark) * shade + 127u) / 255u;
        }
      }
    }

    // Rotate two of the bind-space axes about a fixed anchor. This is
    // a rigid attachment, so compute the motion once for the whole run.
    Motion pivot (Motion m,
                  const Vec3& at,
                  radians_t angle,
                  Vec3 Motion::* first,
                  Vec3 Motion::* second) {
      const Vec3 fixed = m.apply (at);
      const Vec3 a = m.*first, b = m.*second;
      m.*first = a * libm::cos (angle) + b * libm::sin (angle);
      m.*second = b * libm::cos (angle) - a * libm::sin (angle);
      m.offset = fixed - m.turn (at);
      return m;
    }

    // With a wide cylinder the thumb opposes the other fingers,
    // travelling around its near edge instead of through the vessel.
    // The pair of curves is fitted against the actual 116 mm bottle
    // and 88 mm filter, keeping each section of the thumb its length.
    struct BottleGrip {
      blend_weight_t weight {};
      std::array<Motion, 7> thumb;

      void fit (const AvatarSkeleton& k, const LoadedHiker& mesh, int side) {
        const auto& c = *k.canteen;
        if (!k.hand[side] || (!side && !c.cartridge))
          return;
        const auto& base = side ? c.base : *c.cartridge;
        const auto delta = hand_grip (k, side) - base;
        // The elbow can lead the grasp anywhere around the cylinder.
        // Open the thumb early during approach and close with the pads.
        const auto& normal = direction_value (k.hand[side]->knuckles);
        const auto& axis = direction_value (c.axis);
        const auto miss = delta.numerical_value_in (u::m) -
                          normal * (side ? .051f : .032f) -
                          axis * (side ? .085f : .066f);
        const auto aligned =
          (side ? 1.f : -1.f) *
          dot (cross (normal, axis), direction_value (k.hand[side]->fingers));
        weight = (1.f - smoothstep (.077f, .215f, length (miss))) *
                 smoothstep (.25f, .85f, aligned) * blend_weight[one];
        if (weight <= blend_weight_t {})
          return;
        constexpr std::array filter { .04f,  .69f, 1.24f, 1.40f,
                                      1.13f, .68f, .44f };
        constexpr std::array bottle { .05f,  .84f,  1.41f, 1.62f,
                                      1.49f, 1.22f, 1.06f };
        const auto& bind = rest ()[hand + side];
        const auto turn = [&] (radians_t angle) {
          auto frame = bind;
          const auto c = libm::cos (angle), s = libm::sin (angle);
          frame.y = arr (vec (bind.y) * c + vec (bind.z) * s);
          frame.z = arr (vec (bind.z) * c - vec (bind.y) * s);
          return motion (bind, frame);
        };
        // Clear the rim as the palm closes the last few centimetres.
        // The pad settles back onto the wall once the hand is home.
        const auto gap = length (miss);
        const auto spread = 1.f + (side ? .08f : .22f) *
                                    smoothstep (.003f, .039f, gap) *
                                    (1.f - smoothstep (.07f, .125f, gap));
        const auto first =
          hiker_model::fingers.first_vertex + thumb_start + 56 * side;
        radians_t before {};
        displacement_t prev {}, target {};
        for (int j = 0; j < 7; ++j) {
          displacement_t centre {};
          for (int p = 0; p < 8; ++p)
            centre +=
              displacement (vec (mesh.vertices[first + j * 8 + p].position)) *
              .125f;
          const auto angle = (side ? -bottle[j] : filter[j]) *
                             weight.numerical_value_in (one) * spread * u::rad;
          if (!j)
            target = centre;
          else
            target +=
              displacement (turn ((before + angle) * .5f)
                              .turn (displacement_value (centre - prev)));
          thumb[j] = turn (angle);
          thumb[j].offset = displacement_value (target) -
                            thumb[j].turn (displacement_value (centre));
          prev = centre;
          before = angle;
        }
      }
    };

    // Carry the cross sections in build.py along a curve of fixed
    // length. The first section exits the tie (or the helmet's neck
    // roll), while the ends follow the moving tip of the hair.
    struct HairCurve {
      static constexpr int sections = 12;
      std::array<displacement_t, sections + 1> centre;
      std::array<direction_t, sections + 1> right, forward;
      blend_weight_t saturation;

      HairCurve (const AvatarSkeleton& k, seconds_t clock, bool cloak)
          : saturation (k.wetness) {
        const auto& up = direction_value (k.chest_up);
        const auto back = -direction_value (k.chest_forward);
        const auto side =
          cross (direction_value (k.head_up), direction_value (k.head_forward));
        const auto neck = quantity_cast<isq::displacement> (k.neck - k.pelvis);
        const auto chest =
          quantity_cast<isq::displacement> (k.chest - k.pelvis);
        const bool shell = k.full_face_helmet;
        const bool bag = k.wearing_pack && !k.loose_pack;
        centre[0] = neck + along (k.head_up, (shell ? .045f : .209f) * u::m) -
                    along (k.head_forward, (shell ? .077f : .084f) * u::m);
        constexpr meters_t lock_length = .35f * u::m;
        const auto tip = k.hair_trail - displacement ({}, lock_length, {});
        const auto pull = tip.magnitude () > .0001f * u::m
                            ? direction_value (direction_of (tip))
                            : back;

        // A rounded lip catches the locks on the canvas. Let them
        // fall onto the lid, slide over it, then bend over the edge.
        // Include the rise over the carry loop and the radius of a
        // lock. Otherwise the tips can disappear below the yoke.
        const meters_t lid = (cloak ? .2835f : shell ? .229f : .216f) * u::m;
        const auto rim =
          chest - along (k.chest_forward, (bag ? .32f : .18f) * u::m) +
          along (k.chest_up, bag ? lid + k.pack_lift : .158f * u::m);
        const auto reach = displacement_value (rim - centre[0]);
        const auto collar = normalized (
          up * std::max (.02f, dot (reach, back)) - back * dot (reach, up));
        const auto wind = std::min (
          1.f, scalar_value (k.hair_trail.magnitude () / lock_length));
        const auto loose =
          wind * (1.f - .70f * k.wetness.numerical_value_in (one));
        const radians_t phase = clock * (10.4f * u::rad / u::s);
        const meters_t span = shell ? .318f * u::m : lock_length;
        auto across = side;
        direction_t down {};
        for (int i = 0; i <= sections; ++i) {
          const auto t = static_cast<float> (i) / sections;
          const auto bend =
            (shell ? .39f : .63f) * (1.f - t) * (1.f - t) * (1.f - t);
          auto aim = pull + (back - pull) * bend;
          // Waves travel out from the fixed root. Damp them as the
          // locks soak up water, retaining the tip's slower swing.
          aim +=
            side * (.16f * loose * t * libm::sin (phase - (9.f * t) * u::rad));
          aim +=
            up * (.13f * loose * t * libm::cos (phase - (7.f * t) * u::rad) +
                  loose * loose * .16f * (1.f - .5f * t));
          const auto delta = displacement_value (centre[i] - rim);
          const meters_t edge = dot (delta, back) * u::m;
          if (edge < .056f * u::m) {
            const auto force = std::min (
              1.f, scalar_value ((.056f * u::m - edge) / (.082f * u::m)));
            const auto arc = std::clamp (
              scalar_value ((edge + .06f * u::m) / (.09f * u::m)), 0.f, 1.f);
            const auto support =
              bag ? normalized (up + back * (2.45f * arc * arc)) : collar;
            // A crouching rider can bring the tie below the top of
            // the pack. Push up more firmly from inside the lid.
            const meters_t gap =
              bag ? (dot (delta, up) + .049f * arc * arc) * u::m : meters_t {};
            const auto spring = (gap < meters_t {} ? 28.f : 12.f) / u::m;
            const auto contact =
              dot (aim, support) +
              std::clamp (scalar_value (gap * spring), -.84f, 1.f);
            aim -= support * (force * std::min (0.f, contact));
            aim += back * (force * std::max (0.f, .27f - dot (aim, back)));
          }
          // Limit the change in tangent over one section. A gust
          // from behind must not fold the tips back into the neck.
          aim += back * std::max (0.f, -.08f - dot (aim, back));
          if (length2 (aim) < 1e-6f)
            aim = back;
          if (i) {
            const auto& from = direction_value (down);
            const auto turn = normalized (aim) - from;
            aim = from +
                  turn * std::min (.64f, .36f / std::max (.1f, length (turn)));
          }
          down = unit_direction (normalized (aim));
          const auto& axis = direction_value (down);
          // Transport the last transverse axis. Rebuilding each ring
          // from a fixed up vector would flip a trailing lock end on.
          across -= axis * dot (across, axis);
          if (length2 (across) < 1e-6f)
            across = cross (std::abs (dot (axis, up)) < .9f ? up : back, axis);
          across = normalized (across);
          right[i] = unit_direction (across);
          forward[i] = unit_direction (cross (axis, across));
          if (i < sections)
            centre[i + 1] =
              centre[i] + along (down, span / static_cast<float> (sections));
        }
      }

      // Pitch the free lengths about the tie until the first lock
      // settles onto the actual canvas. Only the yoke is a support.
      // Let a strong wind lift the locks away from the folds.
      void drape (const AvatarSkeleton& k,
                  Cloth::Surface cape,
                  std::span<const Vertex> verts) {
        if (cape.offsets.empty () || k.full_face_helmet)
          return;
        const auto up = direction_value (k.chest_up);
        const auto face = direction_value (k.chest_forward);
        const auto axis = cross (up, face);
        const auto local = [&] (displacement_t p) {
          const auto v = displacement_value (p - centre[0]);
          return displacement (
            Vec3 (dot (v, axis), dot (v, up), dot (v, face)));
        };
        constexpr int width = Cloth::columns;
        constexpr int rows = 5;
        std::array<displacement_t, rows * width> lid;
        for (std::size_t i = 0; i < lid.size (); ++i)
          lid[i] = local (cape.offsets[i]);
        const auto wind = meters_value (k.hair_trail.magnitude ());
        radians_t tilt =
          -.132f * (1.f - smoothstep (.115f, .245f, wind)) * u::rad;
        bool covered = false;
        constexpr auto& locks = hiker_model::tresses;
        for (const auto& v :
             verts.subspan (locks.first_vertex, locks.vertex_count)) {
          // The forward-facing underside of a lock wraps the lid.
          // Skip the tied roots and the top of each section.
          if (v.position[1] > 1.661f || v.normal[2] < .28f)
            continue;
          const auto [p, n] = bend (displacement (vec (v.position)),
                                    unit_direction (vec (v.normal)));
          if (dot (direction_value (n), up) > .72f)
            continue;
          const auto q = displacement_value (local (p));
          if (q[2] > -.065f)
            continue;
          const auto trace = [&] (const auto& a, const auto& b, const auto& c) {
            const auto e = b - a, f = c - a, m = q - a;
            const auto area = e[0] * f[2] - f[0] * e[2];
            if (std::abs (area) < 1e-8f)
              return;
            const auto s = (m[0] * f[2] - f[0] * m[2]) / area;
            const auto t = (e[0] * m[2] - m[0] * e[2]) / area;
            if (s < 0.f || t < 0.f || s + t > 1.f)
              return;
            // Rate of change of the height gap under a rotation
            // around the tie. Account for the slope of this fold.
            const auto slope = (e[0] * f[1] - e[1] * f[0]) / area;
            const auto arm = (-q[2] - slope * q[1]) * u::m;
            if (arm < .045f * u::m)
              return;
            const auto gap = (m[1] - s * e[1] - t * f[1]) * u::m;
            covered = true;
            tilt = std::max (
              tilt, scalar_value ((.0015f * u::m - gap) / arm) * u::rad);
          };
          for (int row = 0; row < rows - 1; ++row)
            for (int col = 0; col < width - 1; ++col) {
              const auto j = row * width + col;
              const auto& a = displacement_value (lid[j]);
              const auto& b = displacement_value (lid[j + 1]);
              const auto& c = displacement_value (lid[j + width]);
              const auto& d = displacement_value (lid[j + width + 1]);
              if ((a[0] > q[0] && c[0] > q[0] && b[0] > q[0] && d[0] > q[0]) ||
                  (a[0] < q[0] && c[0] < q[0] && b[0] < q[0] && d[0] < q[0]))
                continue;
              trace (a, b, c);
              trace (b, c, d);
            }
        }
        if (!covered)
          return;
        tilt = std::min (.12f * u::rad, tilt);
        const auto s = libm::sin (tilt), c = libm::cos (tilt);
        const auto turn = [&] (const auto& p) {
          return p + cross (axis, p) * s +
                 cross (axis, cross (axis, p)) * (1.f - c);
        };
        for (int i = 0; i <= sections; ++i) {
          centre[i] =
            centre[0] +
            displacement (turn (displacement_value (centre[i] - centre[0])));
          right[i] = unit_direction (turn (direction_value (right[i])));
          forward[i] = unit_direction (turn (direction_value (forward[i])));
        }
      }

      std::pair<displacement_t, direction_t> bend (displacement_t bind,
                                                   direction_t source) const {
        const auto& p = displacement_value (bind);
        const auto& n = direction_value (source);
        const auto t = std::clamp ((1.739f - p[1]) / .35f, 0.f, 1.f);
        const auto u = t * sections;
        const int i = std::min (sections - 1, static_cast<int> (u));
        const auto at = [i, u] (const auto& field) {
          const auto& a = direction_value (field[i]);
          return a + (direction_value (field[i + 1]) - a) * (u - i);
        };
        const auto x = at (right), z = at (forward);
        const auto& a = displacement_value (centre[i]);
        const auto axis =
          a + (displacement_value (centre[i + 1]) - a) * (u - i);
        const auto bunch = 1.f - .31f * t * saturation.numerical_value_in (one);
        return { displacement (axis + (x * p[0] + z * (p[2] + .094f)) * bunch),
                 unit_direction (x * n[0] + cross (z, x) * n[1] + z * n[2]) };
      }
    };

    // The top of the shorts is a waistband inside the shirt. Taper
    // both layers of denim (including the pocket) into it. Apply the
    // inverse transpose of the taper to the normal before skinning.
    void waistband (position_t& at, direction_t& normal, proportion_t fold) {
      auto& p = position_value (at);
      auto n = direction_value (normal);
      const auto t = std::clamp ((p[1] - .835f) / .12f, 0.f, 1.f);
      const auto scale = 1.f - .13f * t * t * (3.f - 2.f * t);
      n[1] = n[1] * scale +
             (.13f * 6.f * t * (1.f - t) / .12f) * (p[0] * n[0] + p[2] * n[2]);
      // The centre notch still overlaps the yoke as the hem rides up.
      if (p[1] > .96f) {
        const auto rise = .54f * fold.numerical_value_in (one);
        p[1] += rise * (p[1] - .96f);
        n[1] /= 1.f + rise;
      }
      p[0] *= scale;
      p[2] *= scale;
      normal = unit_direction (n);
    }

    // The leading thigh catches its own side of the shirt. Lift first,
    // then slide over the knee as the hip folds. Leaning over the bars
    // also traps the front between the ribs and the waistband.
    struct ShirtHem {
      displacement_t lift[2];
      displacement_t sway;
      proportion_t overlap {};

      ShirtHem (const std::array<Frame, bone_count>& posed,
                displacement_t drift) {
        const auto up = unit_direction (vec (posed[pelvis].y));
        const auto face = unit_direction (vec (posed[pelvis].z));
        const auto bend = smoothstep (
          .03f, .54f, dot (vec (posed[spine].y), direction_value (face)));
        for (int i = 0; i < 2; ++i) {
          const auto axis = vec (posed[thigh + i].y);
          const auto forward =
            smoothstep (.205f, .67f, dot (axis, direction_value (face)));
          const auto folded =
            smoothstep (-.79f, -.20f, dot (axis, direction_value (up)));
          overlap = std::max (overlap, folded * proportion[one]);
          lift[i] =
            along (up,
                   (.030f * forward + .044f * folded + .019f * bend) * u::m) +
            along (face,
                   (.015f * forward * (1.f - folded) + .018f * bend) * u::m);
        }
        // The weave has little stretch downward. Keep lateral and
        // upward motion free under wind and inertia.
        const meters_t stretch =
          dot (displacement_value (drift), direction_value (up)) * u::m;
        sway = drift - along (up, .92f * std::min (meters_t {}, stretch));
      }

      displacement_t
      slide (position_t at, const Motion& hips, direction_t& normal) const {
        const auto& bind = position_value (at);
        if (bind[2] <= -.026f)
          return {};
        auto n = direction_value (normal);
        const auto x = std::clamp ((bind[0] + .06f) / .12f, 0.f, 1.f);
        const auto y = std::clamp ((1.16f - bind[1]) / .203f, 0.f, 1.f);
        const auto z = std::clamp ((bind[2] + .026f) / .143f, 0.f, 1.f);
        const auto side = x * x * (3.f - 2.f * x);
        const auto edge = y * y * (3.f - 2.f * y);
        const auto front = z * z * (3.f - 2.f * z);
        const auto across = displacement_value (lift[1] - lift[0]);
        const auto delta = displacement_value (lift[0]) + across * side;
        const auto weight = edge * front;
        const auto slope = hips.y * (-6.f * y * (1.f - y) / .203f * front) +
                           hips.z * (6.f * z * (1.f - z) / .143f * edge);
        // Transport the shading normal with the smoothed fold.
        n -= slope * (dot (n, delta) / (1.f + dot (slope, delta)));
        n -= hips.x * (dot (n, across) * weight * (6.f * x * (1.f - x) / .12f));
        normal = unit_direction (n);
        return displacement (delta * weight);
      }
    };

    // Both lips, the cheek, and the short hairs rooted around the
    // mouth travel together. The key for opening the jaw stays in
    // charge of the distance between the lips.
    void smile (position_t& at, direction_t& normal, blend_weight_t ease) {
      auto& p = position_value (at);
      auto n = direction_value (normal);
      const auto amount = ease.numerical_value_in (one);
      if (p[1] < 1.59f || p[1] > 1.699f || p[2] < .060f)
        return;
      const auto sign = std::copysign (1.f, p[0]);
      const auto lift = [&] (const position_t& centre,
                             const spatial_extent_t& radius,
                             const displacement_t& shift) {
        const auto d = p - position_value (centre);
        const auto& delta = displacement_value (shift);
        const auto& r = radius.numerical_value_ref_in (u::m);
        const auto grad = Vec3 (
          d[0] / (r[0] * r[0]), d[1] / (r[1] * r[1]), d[2] / (r[2] * r[2]));
        const auto blend = std::max (0.f, 1.f - dot (d, grad));
        if (blend > 0.f) {
          p += delta * (amount * blend * blend);
          const auto slope = grad * (-4.f * amount * blend);
          n -= slope * (dot (n, delta) / (1.f + dot (slope, delta)));
        }
      };
      // Spread the lift into the cheek around each mouth corner.
      lift (position (Vec3 (.028f * sign, 1.629f, .130f)),
            spatial_extent_in_metres (Vec3 (.034f, .032f, .036f)),
            displacement (Vec3 (sign * .0032f, .0035f, -.0017f)));
      lift (position (Vec3 (.047f * sign, 1.657f, .108f)),
            spatial_extent_in_metres (Vec3 (.037f, .037f, .045f)),
            displacement (Vec3 (sign * .0008f, .0026f, .0011f)));
      normal = unit_direction (normalized (n));
    }

    // Follow the inner rolled edge over the ribs. It moves with the
    // fitted shirt and the wearer's breathing. Move the gripping arm
    // with it, leaving the other hand and the torso alone.
    auto dressed_pose (const AvatarSkeleton& k,
                       const LoadedHiker& mesh,
                       std::span<const Vertex> verts,
                       const ChestWall& lungs) {
      if (k.strap_hold <= blend_weight_t {})
        return pose (k);
      static const auto station = [&] {
        constexpr auto part = hiker_model::harness;
        const auto web = std::span (mesh.vertices)
                           .subspan (part.first_vertex, part.vertex_count);
        const auto point = position (Vec3 (.110f, 1.419f, .119f));
        const auto closest =
          std::ranges::min_element (web, {}, [&] (const Vertex& v) {
            return (position (vec (v.position)) - point).magnitude ();
          });
        return part.first_vertex + (closest - web.begin ());
      }();
      auto at = position (vec (verts[station].position));
      auto normal = unit_direction (vec (verts[station].normal));
      lungs.expand (at, normal);
      auto dressed = k;
      fit_strap_grip (dressed,
                      at - position (vec (mesh.vertices[station].position)));
      return pose (dressed);
    }

    void deform (const AvatarSkeleton& k,
                 const AvatarCustomization& look,
                 const auto& parts,
                 blend_weight_t blink,
                 seconds_t time,
                 const Cloth* cloak,
                 auto&& emit) {
      namespace model = hiker_model;
      const auto verts = cut_for (look.physique);
      const auto& mesh = loaded_hiker ();
      const auto& shapes = mesh.shapes;
      static const auto arcs = finger_arcs (mesh);
      BottleGrip grasp[2];
      if (k.canteen)
        for (int i = 0; i < 2; ++i)
          grasp[i].fit (k, mesh, i);
      const auto& b = k.body;
      const ChestWall lungs (b);
      auto opening = k.mouth_open;
      auto attention = k.focus;
      if (b.active) {
        // The lips part for recovery breaths. Scripted bites and sips
        // retain their own contact shapes. Sleep closes the lids fully.
        if (!b.held) {
          const auto need =
            std::max (0.f, b.depth.numerical_value_in (one) - .32f);
          opening = std::max (
            opening,
            need *
                (.10f * blend_weight[one] + .42f * b.inhale + .25f * b.exhale) +
              b.gasp * (.13f + .18f * b.inhale.numerical_value_in (one)));
        }
        attention = std::max (attention, .55f * b.arousal + .17f * b.gasp);
        blink = std::max (
          blink, b.fatigue * (.14f + .08f * b.exhale.numerical_value_in (one)));
      }
      const auto ease = b.ease * (1.f - opening.numerical_value_in (one)) *
                        (1.f - k.eyes_closed.numerical_value_in (one));
      constexpr meters_t still = .00001f * u::m;
      const bool moving_hem = k.hem_sway.magnitude () > still;
      const bool moving_cuffs = k.sleeve_sway[0].magnitude () > still ||
                                k.sleeve_sway[1].magnitude () > still;
      const auto posed = dressed_pose (k, mesh, verts, lungs);
      const auto moves = rig::motions (posed, rest (), k.pelvis);
      const ShirtHem hem (posed, k.hem_sway);
      Motion pack = pivot (moves[chest],
                           Vec3 (0, 1.48f, -.16f),
                           k.pack_roll,
                           &Motion::x,
                           &Motion::y);
      pack.offset += direction_value (k.chest_up) * meters_value (k.pack_lift);
      if (k.loose_pack) {
        // Keep the original customised pack, material runs and motion
        // indices while the hiker slips out of the shoulder straps.
        const auto& loose = *k.loose_pack;
        pack.z = direction_value (loose.forward);
        pack.y = direction_value (loose.up);
        pack.x = cross (pack.y, pack.z);
        pack.offset = position_value (loose.centre) -
                      position_value (k.pelvis) -
                      pack.turn (Vec3 (0, 1.237f, -.224f));
      }
      const Motion tabs = pivot (
        pack, Vec3 (0, 1.335f, -.302f), k.strap_swing, &Motion::y, &Motion::z);
      const auto pull =
        moves[chest].turn (displacement_value (k.strap_travel ()));
      // Anchor both tips at the knot, letting the bend grow toward
      // the free edge. Tailoring moves the knot with the shirt.
      const auto knot = vec (verts[model::tails.first_vertex].position);
      const Motion scarf = pivot (
        pivot (moves[chest], knot, -k.scarf_pitch, &Motion::y, &Motion::z),
        knot,
        -k.scarf_sway,
        &Motion::y,
        &Motion::x);
      // Rotate the gaze around each eyeball. A sideways translation
      // can push the catchlight out through the closed upper lid.
      // Looking aside, following a moving point and glancing at the
      // pack can coincide. Limit their sum to the sealed lid arc.
      const auto excursion =
        std::clamp (k.eyes_aside, -.008f * u::m, .008f * u::m);
      // Centre each iris in its lid opening. Fade the inward correction
      // on side glances so neither eye exceeds the closed lid arc.
      const auto inset = .32f * (.008f * u::m - abs (excursion));
      const auto left = libm::atan2 (excursion + inset, .020f * u::m);
      const auto right = libm::atan2 (excursion - inset, .020f * u::m);
      const std::array cosine { libm::cos (left), libm::cos (right) };
      const std::array sine { libm::sin (left), libm::sin (right) };
      for (const auto* part : parts) {
        if (!part)
          continue;
        std::optional<HairCurve> locks;
        if (part == &model::tresses &&
            (look.hairstyle == HairStyle::Long ||
             k.hair_trail.magnitude () > meters_t {})) {
          locks.emplace (k, time, cloak != nullptr);
          if (cloak)
            locks->drape (k, cloak->surface (), verts);
        }
        blend_weight_t weight {};
        if (part == &model::lids)
          weight = blink;
        else if (part == &model::expression)
          weight = attention;
        else if (part->first_vertex >= model::jaw.first_vertex &&
                 part->first_vertex < shape_end)
          weight = opening;
        const bool on_trunk =
          b.active && (part == &model::clothes || part == &model::harness ||
                       part == &model::kerchief || part == &model::tails);
        const bool cheek = ease > blend_weight_t {} &&
                           (part == &model::face || part == &model::jaw ||
                            part == &model::beard || part == &model::goatee ||
                            part == &model::moustache);
        const Motion* attached = part == &model::pack   ? &pack
                                 : part == &model::tabs ? &tabs
                                                        : nullptr;
        const std::size_t end = part->first_vertex + part->vertex_count;
        for (std::size_t i = part->first_vertex; i < end; ++i) {
          const Vertex& v = verts[i];
          Vec3 p = vec (v.position);
          Vec3 n = vec (v.normal);
          if (part == &model::pupils) {
            const auto side = p[0] < 0.f ? 0 : 1;
            const auto turn = [c = cosine[side],
                               s = sine[side]] (const Vec3& v) {
              return Vec3 (c * v[0] + s * v[2], v[1], c * v[2] - s * v[0]);
            };
            const auto eye =
              displacement (p[0] < 0.f ? -model::eye_x : model::eye_x,
                            model::eye_y,
                            model::eye_z);
            const auto centre = displacement_value (eye);
            p = centre + turn (p - centre);
            n = turn (n);
          } else if (part == &model::fingers || weight > blend_weight_t {}) {
            auto t = weight.numerical_value_in (one);
            if (part == &model::fingers) {
              const auto& arc = arcs[i - model::fingers.first_vertex];
              const int side = v.bone[0] == hand ? 0 : 1;
              const auto relax = k.relax[side];
              t = std::clamp (1.f - relax.numerical_value_in (one), 0.f, 1.f);
              if (grasp[side].weight > blend_weight_t {}) {
                t += (arc.round_grip.numerical_value_in (one) - t) *
                     grasp[side].weight.numerical_value_in (one);
                if (arc.section >= 0) {
                  const auto& bend = grasp[side].thumb[arc.section];
                  p = bend.apply (p);
                  n = bend.turn (n);
                }
              }
              if (k.point[side] > blend_weight_t {}) {
                // Index extended straight; middle, ring and pinky curled into
                // the palm; thumb tucked neatly over the middle finger.
                constexpr std::array target { 0.f, 1.f, 1.f, 1.f, .82f };
                const auto w = k.point[side].numerical_value_in (one);
                t += (target[arc.finger] - t) * w;
                p += displacement_value (arc.straight) * w;
              }
              t += arc.follow.numerical_value_in (one) * t * (1.f - t);
              p += displacement_value (arc.lift) * (4.f * t * (1.f - t));
            }
            const auto& delta = shapes[i - shape_begin];
            p += vec (delta.position) * t;
            n += vec (delta.normal) * t;
          }
          const bool waist = part == &model::legs && p[1] > .835f;
          if (on_trunk || cheek || waist) {
            auto at = position (p);
            auto normal = unit_direction (n);
            if (on_trunk)
              lungs.expand (at, normal);
            else if (waist)
              waistband (at, normal, hem.overlap);
            else
              smile (at, normal, ease);
            p = position_value (at);
            n = direction_value (normal);
          }
          const Motion& first = attached ? *attached : moves[v.bone[0]];
          Vec3 point = first.apply (p), normal = first.turn (n);
          if (part == &model::harness && k.strap_pull != meters_t {}) {
            point += pull * strap_flex (position (p)).numerical_value_in (one);
          } else if (part == &model::tails) {
            const float flex = std::clamp ((1.443f - p[1]) * 10.f, 0.f, 1.f);
            point += (scarf.apply (p) - point) * flex;
            normal += (scarf.turn (n) - normal) * std::min (1.f, 2.f * flex);
          } else if (v.weight[1] > 0) {
            float total = v.weight[0];
            point *= total;
            normal *= total;
            for (int j = 1; j < 4 && v.weight[j] > 0; ++j) {
              const Motion& m = moves[v.bone[j]];
              point += m.apply (p) * v.weight[j];
              normal += m.turn (n) * v.weight[j];
              total += v.weight[j];
            }
            point *= 1.0f / total;
          }
          if (locks) {
            const auto [at, axis] =
              locks->bend (displacement (p), unit_direction (n));
            point = displacement_value (at);
            normal = direction_value (axis);
          } else if (part == &model::clothes && p[1] < 1.16f) {
            if (moving_hem)
              loose_edge (point,
                          normal,
                          {},
                          unit_direction (-moves[pelvis].y),
                          hem.sway,
                          std::clamp ((1.16f - p[1]) / .20f, 0.f, 1.f) *
                            proportion[one],
                          .20f * u::m,
                          &moves[pelvis]);
            auto surface = unit_direction (normal);
            point += displacement_value (
              hem.slide (position (p), moves[pelvis], surface));
            normal = direction_value (surface);
          } else if (moving_cuffs && part == &model::arms && p[1] > 1.22f &&
                     std::string_view (
                       model::palette_names[mesh.paint_ids[i]]) != "skin") {
            const int arm = p[0] > 0.f;
            const auto root =
              quantity_cast<isq::displacement> (k.shoulder[arm] - k.pelvis);
            const auto down = unit_direction (vec (posed[upper_arm + arm].y));
            loose_edge (point,
                        normal,
                        root,
                        down,
                        k.sleeve_sway[arm],
                        std::clamp ((1.42f - p[1]) / .15f, 0.f, 1.f) *
                          proportion[one],
                        .15f * u::m);
          }
          emit (i, point, length2 (normal) > 1e-12f ? normalized (normal) : n);
        }
      }
    }
  }

  void skin (const AvatarSkeleton& k,
             std::vector<Vec3>& points,
             std::vector<Vec3>& normals) {
    points.resize (vertices ().size ());
    normals.resize (points.size ());
    deform (k,
            AvatarCustomization {},
            pieces ({}, false, true, false, false, false, true),
            k.eyes_closed,
            {},
            nullptr,
            [&] (std::size_t i, const Vec3& p, const Vec3& n) {
              points[i] = position_value (k.pelvis) + p;
              normals[i] = n;
            });
  }

  namespace {
    // Each companion outfit repaints the clothes and leaves the rest --
    // skin, boots, buttons, buckles -- as modelled.
    struct Repaint {
      std::string_view name;
      DisplayColor colour;
    };

    const std::array<std::array<Repaint, 10>, outfit_count - 1>
      repainted_outfits = { {
        // green_jacket: forest green jacket, orange cap, khaki trousers
        { {
          { "jacket", { 0.30f, 0.46f, 0.24f } },
          { "jacket_dark", { 0.20f, 0.32f, 0.17f } },
          { "cap", { 0.93f, 0.52f, 0.12f } },
          { "cap_dark", { 0.76f, 0.38f, 0.08f } },
          { "denim", { 0.55f, 0.50f, 0.38f } },
          { "denim_dark", { 0.44f, 0.40f, 0.30f } },
          { "pack", { 0.50f, 0.40f, 0.27f } },
          { "pack_dark", { 0.38f, 0.30f, 0.20f } },
          { "bedroll", { 0.24f, 0.38f, 0.56f } },
          { "hair", { 0.80f, 0.62f, 0.30f } },
        } },
        // rust_jacket: falu-rust jacket, cream cap, dark charcoal trousers
        { {
          { "jacket", { 0.68f, 0.26f, 0.18f } },
          { "jacket_dark", { 0.50f, 0.18f, 0.12f } },
          { "cap", { 0.90f, 0.85f, 0.72f } },
          { "cap_dark", { 0.72f, 0.67f, 0.55f } },
          { "denim", { 0.28f, 0.30f, 0.34f } },
          { "denim_dark", { 0.20f, 0.22f, 0.25f } },
          { "pack", { 0.36f, 0.42f, 0.30f } },
          { "pack_dark", { 0.26f, 0.31f, 0.22f } },
          { "bedroll", { 0.78f, 0.64f, 0.26f } },
          { "hair", { 0.28f, 0.20f, 0.14f } },
        } },
        // ochre_jacket: mustard-ochre jacket, navy cap, slate trousers
        { {
          { "jacket", { 0.82f, 0.62f, 0.18f } },
          { "jacket_dark", { 0.62f, 0.45f, 0.12f } },
          { "cap", { 0.18f, 0.28f, 0.46f } },
          { "cap_dark", { 0.12f, 0.19f, 0.34f } },
          { "denim", { 0.35f, 0.40f, 0.44f } },
          { "denim_dark", { 0.26f, 0.30f, 0.34f } },
          { "pack", { 0.46f, 0.32f, 0.24f } },
          { "pack_dark", { 0.34f, 0.22f, 0.16f } },
          { "bedroll", { 0.56f, 0.24f, 0.22f } },
          { "hair", { 0.52f, 0.34f, 0.18f } },
        } },
        // plum_jacket: heather-plum jacket, sage cap, warm grey trousers
        { {
          { "jacket", { 0.48f, 0.28f, 0.46f } },
          { "jacket_dark", { 0.34f, 0.19f, 0.33f } },
          { "cap", { 0.58f, 0.68f, 0.54f } },
          { "cap_dark", { 0.44f, 0.52f, 0.40f } },
          { "denim", { 0.46f, 0.44f, 0.42f } },
          { "denim_dark", { 0.34f, 0.33f, 0.31f } },
          { "pack", { 0.60f, 0.48f, 0.32f } },
          { "pack_dark", { 0.46f, 0.36f, 0.23f } },
          { "bedroll", { 0.30f, 0.48f, 0.42f } },
          { "hair", { 0.20f, 0.16f, 0.14f } },
        } },
        // teal_jacket: fjord-teal jacket, yellow cap, olive trousers
        { {
          { "jacket", { 0.16f, 0.50f, 0.52f } },
          { "jacket_dark", { 0.10f, 0.36f, 0.38f } },
          { "cap", { 0.90f, 0.74f, 0.22f } },
          { "cap_dark", { 0.72f, 0.56f, 0.14f } },
          { "denim", { 0.40f, 0.42f, 0.32f } },
          { "denim_dark", { 0.30f, 0.32f, 0.24f } },
          { "pack", { 0.56f, 0.34f, 0.24f } },
          { "pack_dark", { 0.42f, 0.24f, 0.17f } },
          { "bedroll", { 0.82f, 0.42f, 0.22f } },
          { "hair", { 0.72f, 0.54f, 0.26f } },
        } },
        // pine_jacket: dark pine jacket, rust cap, sand trousers
        { {
          { "jacket", { 0.18f, 0.34f, 0.28f } },
          { "jacket_dark", { 0.11f, 0.24f, 0.19f } },
          { "cap", { 0.76f, 0.32f, 0.20f } },
          { "cap_dark", { 0.58f, 0.22f, 0.13f } },
          { "denim", { 0.62f, 0.56f, 0.44f } },
          { "denim_dark", { 0.48f, 0.43f, 0.33f } },
          { "pack", { 0.34f, 0.32f, 0.38f } },
          { "pack_dark", { 0.24f, 0.22f, 0.28f } },
          { "bedroll", { 0.76f, 0.68f, 0.36f } },
          { "hair", { 0.42f, 0.28f, 0.16f } },
        } },
        // berry_jacket: lingonberry jacket, slate cap, dark denim trousers
        { {
          { "jacket", { 0.68f, 0.22f, 0.34f } },
          { "jacket_dark", { 0.48f, 0.14f, 0.24f } },
          { "cap", { 0.34f, 0.42f, 0.48f } },
          { "cap_dark", { 0.24f, 0.30f, 0.36f } },
          { "denim", { 0.24f, 0.30f, 0.40f } },
          { "denim_dark", { 0.17f, 0.22f, 0.30f } },
          { "pack", { 0.54f, 0.46f, 0.34f } },
          { "pack_dark", { 0.40f, 0.34f, 0.24f } },
          { "bedroll", { 0.38f, 0.52f, 0.30f } },
          { "hair", { 0.86f, 0.72f, 0.44f } },
        } },
      } };
  }

  namespace {
    thread_local const AvatarCustomization* active_avatar = nullptr;
    thread_local bool active_headless = false;
    thread_local ScopedStream* active_stream = nullptr;
    thread_local unsigned avatar_depth = 0;

    constexpr std::uint64_t body_id (std::uint32_t slot) {
      return 0x4849000000000000ULL + (std::uint64_t (slot) << 8);
    }

    seconds_t body_clock (std::uint32_t slot, seconds_t time) {
      return time + (slot % 13) * 2.71f * u::s;
    }
  }

  ScopedStream::ScopedStream (render::Renderer& r,
                              std::uint32_t slot,
                              seconds_t time)
      : ScopedStream (static_cast<render::DeformedRenderer&> (r), slot, time) {
    m_detail = render::surface_detail (r);
  }

  ScopedStream::ScopedStream (render::DeformedRenderer& r,
                              std::uint32_t slot,
                              seconds_t time) noexcept
      : m_renderer (r), m_base (body_id (slot)),
        m_clock (body_clock (slot, time)), m_previous (active_stream) {
    active_stream = this;
  }

  ScopedStream::~ScopedStream () {
    active_stream = m_previous;
  }

  ScopedAvatar::ScopedAvatar (const AvatarCustomization* style) noexcept
      : m_previous (active_avatar) {
    active_avatar = style;
    ++avatar_depth;
  }

  const AvatarCustomization& ScopedAvatar::wearer () noexcept {
    static const AvatarCustomization standard {};
    return active_avatar ? *active_avatar : standard;
  }

  bool ScopedAvatar::has_backpack () noexcept {
    return !active_avatar || !active_avatar->gardener ();
  }

  ScopedAvatar::~ScopedAvatar () noexcept {
    --avatar_depth;
    active_avatar = m_previous;
  }

  ScopedHeadless::ScopedHeadless (bool headless) noexcept
      : m_previous (active_headless) {
    active_headless = headless;
  }

  ScopedHeadless::~ScopedHeadless () noexcept {
    active_headless = m_previous;
  }

  DisplayColor outfit_colour (std::size_t colour, Outfit outfit) {
    const auto names = colour_names ();
    const std::size_t index = static_cast<std::size_t> (outfit);
    if (index > 0 && index < outfit_count)
      for (const Repaint& repaint : repainted_outfits[index - 1])
        if (repaint.name == names[colour])
          return repaint.colour;
    return colours ()[colour];
  }

  DisplayColor jacket_colour (Outfit outfit, DisplayColor fallback) {
    const auto names = colour_names ();
    for (std::size_t c = 0; c < names.size (); ++c)
      if (std::string_view (names[c]) == "jacket")
        return outfit_colour (c, outfit);
    return fallback;
  }

  namespace {
    // The skirt and ponytail use the wearer's regular cloth motion.
    // The fixed outfit has its own waist bag, including during transfers.
    AvatarSkeleton dressed_body (const AvatarSkeleton& pose, bool gardener) {
      auto body = pose;
      if (gardener) {
        body.wearing_pack = false;
        body.loose_pack.reset ();
        body.strap_hold = {};
        body.strap_pull = {};
      }
      return body;
    }

    bool silhouette (render::DeformedCaster& caster,
                     const auto& visible,
                     const rig::Body& mesh,
                     std::span<const std::array<float, 3>> xyz,
                     const render::MeshTransform& transform) {
      std::array<render::DrawList::Run,
                 std::tuple_size_v<std::remove_cvref_t<decltype (visible)>>>
        runs {};
      std::size_t count = 0, end = 0;
      for (const auto* part : visible) {
        if (!part || part == &hiker_model::lenses)
          continue;
        end =
          std::max<std::size_t> (end, part->first_vertex + part->vertex_count);
        const auto first = part->first_triangle * 3;
        if (!count || runs[count - 1].first + runs[count - 1].count != first)
          runs[count++].first = first;
        runs[count - 1].count += part->triangle_count * 3;
      }
      return caster.silhouette ({ xyz.first (end),
                                  mesh.corners,
                                  std::span (runs).first (count),
                                  transform });
    }
  }

  void cast_shadow (render::Renderer& r,
                    const AvatarSkeleton& k,
                    position_t origin,
                    seconds_t time,
                    const Mat4& basis) {
    // At a few millimetres per shadow texel an ellipsoid covering the
    // torso can cast a moving stripe *on* the shirt. In a tight shot
    // the sun gets the actual opaque parts of the posed mesh, including
    // a cap brim and the gap under a strap. No colours or normals cross
    // the bus. The normal view and the ray-query budget keep their proxies.
    const auto model = [&] (position_t p) {
      return basis * Mat4::translation (position_value (p));
    };
    const auto centre =
      origin + position (basis.transform_point (position_value (k.pelvis)))
                 .delta_from_zero ();
    auto* fine = r.deformed_caster (centre);
    const AvatarCustomization standard {};
    const auto style = ScopedAvatar::wearer ().dressed ();
    if (fine) {
      static thread_local std::vector<std::array<float, 3>> xyz;
      const auto slot = ScopedGarments::owner ();
      time = body_clock (slot, time);
      auto dressed = dressed_body (k, style.gardener ());
      const auto* cloak = fit_garments (
        dressed, style.gardener () ? standard : style, origin, body_id (slot));
      const render::MeshTransform transform { model (k.pelvis), origin };
      bool proxy = false;
      if (style.gardener ()) {
        const auto visible = gardener::pieces (dressed, false, style);
        const auto posed = gardener::deform (dressed, visible, style.portrait);
        xyz.resize (posed.size ());
        for (const auto* part : visible)
          if (part)
            for (std::size_t i = part->first_vertex;
                 i < part->first_vertex + part->vertex_count;
                 ++i)
              xyz[i] = arr (displacement_value (posed[i].point));
        proxy = silhouette (*fine,
                            visible,
                            gardener::model_for (style.portrait).mesh,
                            xyz,
                            transform);
      }
      if (!style.gardener () || k.skates || k.skis) {
        const auto& mesh = loaded_hiker ();
        const auto visible = pieces (style,
                                     false,
                                     k.wearing_pack,
                                     k.skates,
                                     k.skis,
                                     k.full_face_helmet,
                                     false,
                                     k.loose_pack.has_value ());
        const auto panel = cloak ? cloak->surface () : Cloth::Surface {};
        xyz.resize (std::max (mesh.vertices.size (), panel.offsets.size ()));
        bool trace_cloak = false;
        if (!panel.corners.empty ()) {
          // Borrow the rig's scratch space. The caster retains only the
          // immutable indices, so the body may overwrite xyz immediately.
          for (std::size_t i = 0; i < panel.offsets.size (); ++i) {
            const auto& p = displacement_value (panel.offsets[i]);
            xyz[i] = { p[0], p[1], p[2] };
          }
          render::DrawList::Run run {};
          run.count = static_cast<std::uint32_t> (panel.corners.size ());
          trace_cloak =
            fine->silhouette ({ std::span (xyz).first (panel.offsets.size ()),
                                panel.corners,
                                std::span (&run, 1),
                                { model (panel.root), origin } });
        }
        deform (dressed,
                style,
                visible,
                std::max (eye_blink (time, dressed.body.fatigue),
                          dressed.eyes_closed),
                time,
                cloak,
                [&] (std::size_t i, const Vec3& p, const Vec3&) {
                  xyz[i] = { p[0], p[1], p[2] };
                });
        proxy = silhouette (*fine, visible, mesh, xyz, transform) ||
                trace_cloak || proxy;
      }
      if (!proxy)
        return;
    }

    // Reuse one mesh for the articulated silhouette, even in first
    // person. Include the soles so the shadow reaches the ground.
    static constexpr int shadow_key = 0;
    const auto& sphere = r.cached_resource<render::MeshPtr> (
      &shadow_key, [] (render::Renderer& renderer) {
        render::DrawList dl;
        dl.sphere (1.f * u::m, 8, 6);
        return renderer.create_mesh (dl);
      });

    const auto limb = [&] (position_t a, position_t b, meters_t radius) {
      const displacement_t delta = quantity_cast<isq::displacement> (b - a);
      const Frame axes =
        frame (a, displacement_value (delta), direction_value (k.forward));
      const meters_t extent = .5f * delta.magnitude () + .74f * radius;
      const auto local =
        basis *
        Mat4::basis (vec (axes.x) * meters_value (radius),
                     vec (axes.y) * meters_value (extent),
                     vec (axes.z) * meters_value (radius),
                     position_value (a) + displacement_value (delta) * .5f);
      if (fine)
        fine->ray_proxy (*sphere, { local, origin });
      else
        r.draw_mesh_at (*sphere, { local, origin });
    };
    limb (k.pelvis, k.neck, .205f * u::m);
    limb (k.shoulder[0], k.shoulder[1], .112f * u::m);
    limb (k.neck,
          k.head + quantity_cast<isq::position_vector> (
                     along (k.head_up, .084f * u::m)),
          .132f * u::m);
    if (style.gardener () && style.portrait == Portrait::Ieva) {
      if (!k.full_face_helmet) {
        const auto high = k.head + quantity_cast<isq::position_vector> (
                                     along (k.head_up, .091f * u::m));
        const auto axis =
          cross (direction_value (k.head_up), direction_value (k.head_forward));
        const auto brim =
          basis * Mat4::basis (axis * .196f,
                               direction_value (k.head_up) * .022f,
                               direction_value (k.head_forward) * .214f,
                               position_value (high));
        if (fine)
          fine->ray_proxy (*sphere, { brim, origin });
        else
          r.draw_mesh_at (*sphere, { brim, origin });
      }
    } else if (k.loose_pack) {
      const auto& p = *k.loose_pack;
      const auto half =
        quantity_cast<isq::position_vector> (along (p.up, .172f * u::m));
      limb (p.centre - half, p.centre + half, .19f * u::m);
    } else if (style.gardener ()
                 ? style.portrait == Portrait::MBrock && !style.day_off
                 : k.wearing_pack) {
      const auto back = quantity_cast<isq::position_vector> (
        along (k.chest_forward, -.23f * u::m));
      limb (k.waist + back, k.neck + back, .194f * u::m);
    }
    for (int i = 0; i < 2; ++i) {
      limb (k.hip[i], k.knee[i], .115f * u::m);
      limb (k.knee[i], k.ankle[i], .085f * u::m);
      const auto axis = k.toe[i] - k.heel[i];
      const auto instep = k.ankle[i] - (k.heel[i] + .27f * axis);
      limb (k.heel[i] + .78f * instep + .1f * axis,
            k.toe[i] + .68f * instep - .1f * axis,
            .067f * u::m);
      if (k.skis) {
        limb (k.heel[i] - 2.64f * axis, k.toe[i] + 2.89f * axis, .059f * u::m);
      }
      limb (k.shoulder[i], k.elbow[i], .088f * u::m);
      limb (k.elbow[i], hand_grip (k, i), .065f * u::m);
    }
  }

  namespace {
    using Palette =
      std::array<DisplayColor, hiker_model::palette_names.size ()>;

    struct Swatches {
      std::span<const DisplayColor> colours;
      std::span<const render::Surface> finishes;
    };

    // The exported model fixes all three domains. One draw lends its
    // vertices to the renderer or expands them into the draw list before
    // the next wearer reuses the space. Nothing here travels with a pose.
    struct FigureBuffers {
      static constexpr auto count =
        std::max ({ hiker_model::body.vertex_count,
                    gardener_model::body.vertex_count,
                    cecilia_model::body.vertex_count,
                    marcel_model::body.vertex_count,
                    mbrock_model::body.vertex_count });
      std::array<render::Vertex, count> vertices;
      std::array<std::uint8_t, count> shade;
      std::optional<AvatarCustomization> previous;
      Palette custom;
      // The paint index in either Arrow bundle is one byte.
      std::array<DisplayColor, 256> soaked;
      std::array<render::Surface, 256> damp;

      Swatches swatches (const LoadedHiker& mesh,
                         Outfit outfit,
                         const AvatarCustomization* style,
                         blend_weight_t saturation) & {
        static const auto wardrobe = [] {
          std::array<Palette, outfit_count> outfits;
          for (std::size_t o = 0; o < outfits.size (); ++o)
            for (std::size_t c = 0; c < outfits[o].size (); ++c)
              outfits[o][c] = outfit_colour (c, static_cast<Outfit> (o));
          return outfits;
        }();
        const auto names = colour_names ();
        if (style && previous != *style) {
          previous = *style;
          for (std::size_t c = 0; c < custom.size (); ++c)
            custom[c] = style->paint_for (names[c], mesh.colours[c]);
        }
        const auto& paints =
          style ? custom
                : wardrobe[static_cast<std::size_t> (outfit) % outfit_count];
        return weather (
          mesh, paints, names, hiker_model::surfaces, saturation, false);
      }

      Swatches weather (const rig::Body& mesh,
                        std::span<const DisplayColor> paints,
                        std::span<const char* const> names,
                        std::span<const render::SurfaceDetail> types,
                        blend_weight_t saturation,
                        bool gardener) & {
        if (saturation <= blend_weight_t {})
          return { paints, mesh.finishes };

        // Water fills the spaces between fibres, darkening the dye and
        // replacing the dry fuzz with a broad, low clear-coat highlight.
        // Keep the dry wardrobe cache pristine for the next rider.
        const auto wet = saturation.numerical_value_in (one);
        for (std::size_t c = 0; c < paints.size (); ++c) {
          soaked[c] = paints[c];
          damp[c] = mesh.finishes[c];
          const std::string_view key = names[c];
          using D = render::SurfaceDetail;
          const bool hair = gardener
                              ? types[c] == D::Hair
                              : (key.starts_with ("hair") || key == "stubble" ||
                                 key == "beard_highlight");
          const bool hide = gardener ? types[c] == D::Leather
                                     : (key == "leather" || key == "strap");
          const bool cloth =
            gardener && (types[c] == D::Linen || types[c] == D::Twill ||
                         types[c] == D::Canvas);
          if (!hair && !hide && !cloth && !key.starts_with ("jacket") &&
              !key.starts_with ("denim") && !key.starts_with ("kerchief") &&
              !key.starts_with ("cap") && !key.starts_with ("pack") &&
              !key.starts_with ("bedroll") && key != "wool" &&
              key != "merino" && key != "lace" && key != "nylon")
            continue;
          soaked[c] = mix_display (paints[c],
                                   {},
                                   saturation * (hair   ? .25f
                                                 : hide ? .18f
                                                        : .31f));
          const auto dry = mesh.finishes[c];
          damp[c] =
            render::Surface::of (dry.metallic / 255.f,
                                 dry.roughness / 255.f * (1.f - .47f * wet),
                                 dry.coat / 255.f + (hair ? .14f : .075f) * wet,
                                 (dry.a & 127) / 127.f * (1.f - .68f * wet));
        }
        return { std::span (soaked).first (paints.size ()),
                 std::span (damp).first (paints.size ()) };
      }
    };
  }

  void draw (render::DrawList& dl, const AvatarSkeleton& pose, Outfit outfit) {
    auto* stream = active_stream;
    // A passenger's nested style may draw first during boarding. Reserve
    // slot zero for the primary wearer in both the sun and colour passes.
    std::uint32_t occupant = 0;
    if (stream) {
      if (avatar_depth > 1 || stream->m_primary)
        occupant = stream->m_next++;
      else
        stream->m_primary = true;
    }
    const auto id =
      stream ? stream->m_base + occupant : body_id (ScopedGarments::owner ());
    const seconds_t time =
      stream ? stream->m_clock + occupant * 1.91f * u::s : seconds_t {};
    if (stream) {
      // The walker is posed about zero and translated on the stack.
      // Riders may already supply world joints.
      const auto centre =
        position (position_value (dl.origin ()) +
                  dl.matrix ().transform_point (position_value (pose.pelvis)));
      if (!stream->m_renderer.in_scene (centre, 1.65f * u::m))
        return;
    }
    const AvatarCustomization standard {};
    const auto style = ScopedAvatar::wearer ().dressed ();
    AvatarSkeleton k = dressed_body (pose, style.gardener ());
    const auto* detail = stream ? stream->m_detail : nullptr;
    const auto* cloak = apply_garments (
      dl, k, style.gardener () ? standard : style, id, active_headless, detail);
    // Keep the working set off the call stack and only allocate
    // it on threads that actually pose a figure.
    static thread_local const auto buffers = std::make_unique<FigureBuffers> ();
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    dl.lit (true);
    dl.fogged (true);
    dl.worn (-1);
    dl.plain ();

    auto& packed = buffers->vertices;
    // Keep both rigs on the same streaming and immediate rendering paths.
    const auto record = [&] (const rig::Body& mesh,
                             const auto& visible,
                             const Swatches& swatches,
                             std::size_t skin,
                             std::span<const render::SurfaceDetail> surfaces,
                             std::span<const std::uint8_t> ids,
                             std::span<const std::uint8_t> shade,
                             std::span<const std::uint16_t> corners,
                             std::span<const std::uint16_t> eye_slots,
                             std::uint64_t identity,
                             std::uint32_t variant,
                             auto&& visit) {
      const auto& [paints, finishes] = swatches;
      const auto slot = [&] (std::size_t i) -> std::size_t {
        return eye_slots.empty () ? i : eye_slots[i];
      };
      // Warmth returns gradually across the cheekbones. Keep the
      // colour change relative to the chosen complexion, in all light.
      const auto flush =
        std::clamp (1.65f * k.body.depth.numerical_value_in (one) +
                      .27f * k.body.arousal.numerical_value_in (one) - .42f,
                    0.f,
                    1.f);
      const SurfaceWater water (k);
      const auto complexion = paints[skin];
      dl.push ();
      dl.translate (k.pelvis);
      const auto writer = dl.vertex_writer ();
      visit ([&] (std::size_t i, const Vec3& p, const Vec3& n) {
        const auto id = ids[i];
        const auto& patch = mesh.detail[i];
        const auto wash = mesh.tints[i];
        auto colour = paints[id];
        if (patch.root > blend_weight_t {})
          colour = mix_display (colour, complexion, patch.root);
        const auto blush = flush * patch.flush.numerical_value_in (one);
        const render::PackedRgba8 dye (
          colour.red * wash.red * (1.f + .055f * blush),
          colour.green * wash.green * (1.f - .16f * blush),
          colour.blue * wash.blue * (1.f - .11f * blush));
        const auto normal = unit_direction (n);
        auto& v = packed[slot (i)];
        v = writer.pack (displacement (p), normal, dye);
        v.surface = finishes[id];
        v.wind = shade[i];
        if (patch.root > blend_weight_t {})
          v.wind = static_cast<std::uint8_t> (
            v.wind * (1.f - patch.root.numerical_value_in (one)));
        v.fogged = (v.fogged & 1) | mesh.coat_roughness[id];
        if (detail) {
          using D = render::SurfaceDetail;
          const auto kind = surfaces[id];
          v.flutter =
            static_cast<std::uint8_t> (kind == D::Plain ? D::Solid : kind);
          if (kind != D::Plain) {
            if (kind == D::Skin) {
              v.surface.metallic = patch.transmission;
              auto& rough = v.surface.roughness;
              rough -= std::min (rough, patch.oil);
            }
            const auto film = water.on (kind, normal);
            v.lit = static_cast<std::uint8_t> (
              2.5f + 253.f * film.numerical_value_in (one));
          }
        }
        v.u = patch.u.numerical_value_in (one);
        v.v = patch.v.numerical_value_in (one);
      });

      dl.pop ();
      if (stream) {
        // The visible groups make only a handful of contiguous ranges.
        // The slot of a visible vertex stays fixed throughout the shot.
        // Never compare two different layouts for motion vectors.
        constexpr auto size =
          std::tuple_size_v<std::remove_cvref_t<decltype (visible)>>;
        static_assert (size <= 30);
        std::array<render::DrawList::Run, size> runs {};
        std::size_t count = 0;
        std::uint32_t mask = variant;
        std::size_t end = 0;
        for (std::size_t i = 0; i < visible.size (); ++i) {
          if (const auto* part = visible[i]) {
            mask |= 1u << i;
            end =
              std::max (end, slot (part->first_vertex) + part->vertex_count);
            const auto first = part->first_triangle * 3;
            if (!count ||
                runs[count - 1].first + runs[count - 1].count != first) {
              runs[count].texture = detail;
              runs[count++].first = first;
            }
            runs[count - 1].count += part->triangle_count * 3;
          }
        }
        if (stream->m_renderer.draw_deformed ({ std::span (packed).first (end),
                                                corners,
                                                std::span (runs).first (count),
                                                dl.origin (),
                                                mask },
                                              identity))
          return;
      }
      if (detail)
        dl.set_texture (detail);
      for (const auto* part : visible)
        if (part)
          dl.append_triangles (
            packed,
            std::span (corners).subspan (part->first_triangle * 3,
                                         part->triangle_count * 3));
      if (detail)
        dl.set_texture (nullptr);
    };

    if (style.gardener ()) {
      const auto& model = gardener::model_for (style.portrait);
      const auto& mesh = model.mesh;
      const auto visible = gardener::pieces (k, active_headless, style);
      const auto posed = gardener::deform (k, visible, style.portrait);
      const auto swatches =
        buffers->weather (mesh,
                          style.day_off ? model.casual : mesh.colours,
                          model.names,
                          model.surfaces,
                          k.wetness,
                          true);
      record (mesh,
              visible,
              swatches,
              model.skin,
              model.surfaces,
              mesh.paint_ids,
              mesh.occlusion,
              mesh.corners,
              {},
              id,
              (1u << 30) | (static_cast<std::uint32_t> (style.portrait) << 16),
              [&] (auto&& emit) {
                for (const auto* part : visible)
                  if (part)
                    for (auto i = part->first_vertex;
                         i < part->first_vertex + part->vertex_count;
                         ++i)
                      emit (i,
                            displacement_value (posed[i].point),
                            direction_value (posed[i].normal));
              });
      if (!k.skates && !k.skis)
        return;
    }

    const auto& mesh = loaded_hiker ();
    const auto swatches = buffers->swatches (
      mesh, outfit, active_avatar ? &style : nullptr, k.wetness);
    const auto& ids = k.skates || k.skis ? mesh.skate_paints : mesh.paint_ids;
    const bool compact = stream && active_headless;
    const auto& corners = compact ? mesh.eye_corners : mesh.corners;
    const auto visible = pieces (style,
                                 active_headless,
                                 k.wearing_pack,
                                 k.skates,
                                 k.skis,
                                 k.full_face_helmet,
                                 false,
                                 k.loose_pack.has_value ());
    auto& shade = buffers->shade;
    contact_shade (shade, mesh, visible, k.strap_pull);
    constexpr auto& palette = hiker_model::palette_names;
    constexpr auto skin =
      std::ranges::find (palette, std::string_view ("skin")) - palette.begin ();
    static_assert (skin < palette.size ());
    // Skates and skis have their own index buffer when borrowed by the
    // gardener.
    const auto identity = style.gardener () ? id ^ (1ull << 60) : id;
    record (mesh,
            visible,
            swatches,
            skin,
            hiker_model::surfaces,
            ids,
            shade,
            corners,
            compact ? std::span<const std::uint16_t> (mesh.eye_slots)
                    : std::span<const std::uint16_t> {},
            identity,
            compact ? (1u << 31) : 0,
            [&] (auto&& emit) {
              deform (
                k,
                style,
                visible,
                std::max (eye_blink (time, k.body.fatigue), k.eyes_closed),
                time,
                cloak,
                emit);
            });
  }
}
