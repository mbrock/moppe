#include "survey.hh"
#include "existing.hh"
#include "plot.hh"
#include "structures.hh"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace moppe::garden {
  namespace {
    static_assert (std::endian::native == std::endian::little);

    class Input {
    public:
      explicit Input (const fs::path& path)
          : m_path (path), m_file (path, std::ios::binary) {
        if (!m_file)
          throw std::runtime_error ("Cannot open " + path.string ());
      }

      template <class T>
      T take () {
        T t;
        read (&t, sizeof t);
        return t;
      }

      void read (void* data, std::size_t n) {
        if (!m_file.read (static_cast<char*> (data), n))
          throw std::runtime_error ("Short file " + m_path.string ());
      }

      // Check lengths before allocating, including for removable drives.
      void require (std::uint64_t total) const {
        if (total > 512ull * 1024 * 1024 || fs::file_size (m_path) != total)
          throw std::runtime_error ("Bad survey file " + m_path.string ());
      }

    private:
      fs::path m_path;
      std::ifstream m_file;
    };

    plan_position_t point_from (std::istream& in) {
      float x, z;
      if (!(in >> x >> z) || !std::isfinite (x) || !std::isfinite (z))
        throw std::runtime_error ("Bad survey coordinate");
      return plan_position (x, z);
    }

    template <class F>
    void rows (const fs::path& path, F parse) {
      std::ifstream file (path);
      if (!file)
        throw std::runtime_error ("Cannot open " + path.string ());
      std::string line;
      while (std::getline (file, line)) {
        if (line.empty ())
          continue;
        std::istringstream row (line);
        parse (row);
        if (!row)
          throw std::runtime_error ("Bad record in " + path.string ());
      }
    }

    std::vector<Mark> marks_from (const fs::path& path) {
      std::vector<Mark> result;
      rows (path, [&] (std::istream& row) {
        auto at = point_from (row);
        std::string name;
        std::getline (row >> std::ws, name);
        result.push_back ({ at, name });
      });
      return result;
    }

  }

  spatial::Footprint Fitting::footprint () const {
    auto d = axis.b - axis.a;
    return { { axis.a + d / 2, direction_of (d) }, length (d), depth };
  }

  bool Fitting::contains (plan_position_t p) const {
    return footprint ().contains (p);
  }

  Grid Grid::read (const fs::path& path) {
    Input f (path);
    Grid g;
    g.width = f.take<int> ();
    g.height = f.take<int> ();
    const float x = f.take<float> (), z = f.take<float> ();
    g.first = plan_position (x, z);
    g.spacing = f.take<float> () * u::m;
    if (g.width < 2 || g.height < 2 || g.width > 65536 || g.height > 65536 ||
        !(g.spacing > 0.f * u::m) || !std::isfinite (x + z) ||
        !std::isfinite (meters_value (g.spacing) *
                        std::max (g.width, g.height)))
      throw std::runtime_error ("Invalid ground dimensions");
    auto n = static_cast<std::size_t> (g.width) * g.height;
    f.require (20 + 4 * n);
    g.samples.resize (n);
    f.read (g.samples.data (), 4 * n);
    for (float v : g.samples)
      if (!std::isfinite (v))
        throw std::runtime_error ("Invalid ground sample");
    return g;
  }

  plan_position_t Grid::point (int x, int z) const {
    return first + plan_displacement (spacing * x, spacing * z);
  }

  // For a planar plot, taking differences over the full span avoids
  // magnifying the rounding of individual height samples on a steep site.
  direction_t Grid::plane_normal () const {
    const auto east = (samples.front () - samples[width - 1]) / (width - 1);
    const auto south =
      (samples.front () - samples[width * (height - 1)]) / (height - 1);
    return direction_of (displacement (east * u::m, spacing, south * u::m));
  }

  plan_position_t Grid::limit (plan_position_t p, meters_t inset) const {
    const auto last = point (width - 1, height - 1);
    auto clip = [inset] (meters_t v, meters_t a, meters_t b) {
      auto edge = std::min (inset, (b - a) / 2);
      return std::clamp (v, a + edge, b - edge);
    };
    return plan_position (clip (x_of (p), x_of (first), x_of (last)),
                          clip (z_of (p), z_of (first), z_of (last)));
  }

  std::optional<meters_t> Grid::sample (plan_position_t at) const {
    const auto offset = plan_value (at - first) / meters_value (spacing);
    if (offset.x () < 0 || offset.z () < 0 || offset.x () > width - 1 ||
        offset.z () > height - 1)
      return std::nullopt;
    const auto i = std::min (int (offset.x ()), width - 2);
    const auto j = std::min (int (offset.z ()), height - 2);
    const auto* v = samples.data () + i + j * width;
    const auto u = offset.x () - i, w = offset.z () - j;
    // The survey mesh cuts from southwest to northeast. Interpolate
    // inside that triangle even on the last row or column.
    if (u + w <= 1)
      return (v[0] * (1 - u - w) + v[1] * u + v[width] * w) * si::metre;
    return (v[1] * (1 - w) + v[width] * (1 - u) + v[width + 1] * (u + w - 1)) *
           si::metre;
  }

  void Survey::add_solid (Fitting solid) {
    fittings.push_back (solid);
    auto [a, b, c, d] = solid.footprint ().corners ();
    walls.push_back ({ d, c });
    walls.push_back ({ a, b });
    walls.push_back ({ a, d });
    walls.push_back ({ b, c });
  }

  void Survey::add_building (Building b) {
    marks.push_back ({ plan (b.frame.at), b.name });
    auto end = [&] (int sign) {
      return plan (b.frame.world (displacement (sign * b.width / 2, {}, {})));
    };
    add_solid ({ { end (-1), end (1) },
                 b.depth,
                 b.bottom,
                 y_of (b.frame.at) + b.eaves });
    buildings.push_back (std::move (b));
  }

  Survey Survey::load (const fs::path& dir) {
    if (fs::exists (dir / "plot.txt")) {
      if (fs::exists (dir / "survey.txt"))
        throw std::runtime_error ("Choose either plot.txt or survey.txt");
      auto s = read_plot (dir);
      if (fs::exists (existing_file (s)))
        install_existing (s, Plan::read (s, existing_file (s)));
      return s;
    }
    Survey s;
    s.directory = dir;
    std::ifstream f (dir / "survey.txt");
    std::string header;
    if (!std::getline (f, header) || header != "MOPPE_GARDEN 1")
      throw std::runtime_error ("Missing survey at " + dir.string ());
    std::getline (f, s.name);
    double e, n;
    float h, lat, lon, rotation;
    if (!(f >> e >> n >> h >> lat >> lon >> rotation) || std::abs (lat) > 90 ||
        std::abs (lon) > 180)
      throw std::runtime_error ("Invalid survey origin");
    s.east = e * u::m;
    s.north = n * u::m;
    s.datum = h * u::m;
    s.latitude = lat * u::deg;
    s.longitude = lon * u::deg;
    s.convergence = rotation * u::deg;
    const auto gate = point_from (f);
    s.rear = point_from (f);
    int count;
    if (!(f >> count) || count < 3 || count > 10000)
      throw std::runtime_error ("Invalid cadastral outline");
    std::vector<plan_position_t> corners;
    for (int i = 0; i < count; ++i)
      corners.push_back (point_from (f));
    s.parcel = Parcel (std::move (corners), gate);
    for (auto file : { "plot", "local", "blocks", "region" })
      s.ground.push_back (Grid::read (dir / (std::string (file) + ".height")));
    s.marks = marks_from (dir / "features.txt");
    if (fs::exists (dir / "path.txt"))
      rows (dir / "path.txt",
            [&] (std::istream& row) { s.path.push_back (point_from (row)); });
    s.landmarks = marks_from (dir / "landmarks.txt");
    auto wall_from = [&] (std::istream& row) {
      Segment wall { point_from (row), point_from (row) };
      s.walls.push_back (wall);
    };
    rows (dir / "walls.txt", wall_from);
    if (fs::exists (dir / "places.txt")) {
      rows (dir / "places.txt", [&] (std::istream& row) {
        std::string type, name;
        row >> type;
        if (type == "wall")
          wall_from (row);
        else if (type == "solid") {
          Segment axis { point_from (row), point_from (row) };
          float depth, low, high;
          if (!(row >> depth >> low >> high) || !(depth > 0) || !(high > low) ||
              !std::isfinite (depth + low + high) ||
              length (axis.b - axis.a) < .001f * u::m)
            throw std::runtime_error ("Invalid fixed object");
          s.add_solid ({ axis, depth * u::m, low * u::m, high * u::m });
        } else if (type == "place" && (row >> name))
          s.places.insert (name);
        else
          throw std::runtime_error ("Invalid place description");
      });
      if (s.places.empty () || !fs::exists (dir / "places.mesh") ||
          !fs::exists (dir / "places.rgb"))
        throw std::runtime_error ("Incomplete measured fittings");
    }
    rows (dir / "trees.txt", [&] (std::istream& row) {
      auto foot = s.on_ground (point_from (row));
      float ht, rx, rz, stem;
      std::string kind;
      bool local;
      if (!(row >> ht >> rx >> rz >> stem >> kind >> local) || ht <= 0 ||
          rx <= 0 || rz <= 0 || stem <= 0)
        throw std::runtime_error ("Invalid tree");
      s.trees.push_back (
        { foot, ht * u::m, rx * u::m, rz * u::m, stem * u::m, kind, local });
    });
    if (std::ifstream ref (dir / "scan.txt"); ref) {
      ref >> s.scan_date;
      s.scan_focus = point_from (ref);
    }
    return s;
  }

  meters_t Survey::level (plan_position_t p) const {
    for (const auto& g : ground)
      if (auto h = g.sample (p))
        return *h;
    throw std::out_of_range ("Point outside survey");
  }

  position_t Survey::on_ground (plan_position_t p, meters_t rise) const {
    return at_height (p, level (p) + rise);
  }

  std::optional<position_t> Survey::pick (position_t eye,
                                          direction_t ray) const {
    // A zoomed-out orbit can put the eye beyond the sampled patch.
    // Intersect a plot's plane before checking its finite extent.
    if (local_plot ()) {
      const auto& g = ground.front ();
      const auto n = g.plane_normal ();
      const auto rate = dot (n, ray).numerical_value_in (one);
      if (rate >= -1e-6f)
        return {};
      const auto start = at_height (g.first, g.samples.front () * u::m);
      const auto t = quantity_cast<isq::length> (dot (n, start - eye)) / rate;
      if (t < meters_t {} || t > 9000.f * u::m)
        return {};
      const auto p = plan (moved (eye, along (ray, t)));
      if (auto h = g.sample (p))
        return at_height (p, *h);
      return {};
    }
    // Decrease the step near the ground, then bisect the first crossing.
    meters_t lo {}, hi {};
    if (direction_value (ray)[1] > .2f)
      return {};
    for (int i = 0; i < 384 && hi < 9000.f * u::m; ++i) {
      const auto p = moved (eye, along (ray, hi));
      if (!ground.back ().sample (plan (p)))
        return {};
      const auto gap = y_of (p) - level (plan (p));
      if (gap <= 0.f * u::m) {
        for (int j = 0; j < 13; ++j) {
          const auto mid = (lo + hi) / 2.f;
          const auto q = moved (eye, along (ray, mid));
          (y_of (q) > level (plan (q)) ? lo : hi) = mid;
        }
        return on_ground (plan (moved (eye, along (ray, hi))));
      }
      lo = hi;
      hi += std::max (.25f * u::m, gap * .6f);
    }
    return {};
  }

  bool Survey::clear (plan_position_t at, meters_t radius) const {
    if (!ground.back ().sample (at))
      return false;
    for (const auto& tree : trees)
      if (length (at - plan (tree.foot)) < tree.trunk_radius + radius)
        return false;
    for (auto wall : walls)
      if (wall.touches (at, radius))
        return false;
    for (const auto& object : fittings)
      if (object.contains (at))
        return false;
    for (const auto& item : hardscape)
      if (!item.walkable () &&
          item.footprint ().expanded (radius).contains (at))
        return false;
    for (auto edge : parcel.boundary ())
      if (edge.touches (at, radius))
        return false;
    return true;
  }

  std::vector<Triangle> Survey::fixed_surfaces () const {
    if (local_plot ())
      return fixed_triangles (*this);
    auto path = directory / "roofs.bin";
    Input f (path);
    using Packed = std::array<float, 9>;
    const auto count = fs::file_size (path) / sizeof (Packed);
    f.require (count * sizeof (Packed));
    std::vector<Packed> packed (count);
    f.read (packed.data (), count * sizeof (Packed));
    std::vector<Triangle> result (count);
    for (std::size_t i = 0; i < count; ++i)
      for (int j = 0; j < 3; ++j) {
        const auto* v = &packed[i][3 * j];
        result[i][j] = Vec3 (v[0], v[1], v[2]);
      }
    return result;
  }

  Photo read_photo (const fs::path& path) {
    Input f (path);
    Photo p { f.take<int> (), f.take<int> (), {} };
    if (p.width < 1 || p.width > 16384 || p.height < 1 || p.height > 16384)
      throw std::runtime_error ("Invalid survey image");
    auto n = 3ull * p.width * p.height;
    f.require (8 + n);
    p.rgb.resize (n);
    f.read (p.rgb.data (), n);
    return p;
  }

  render::IndexedMesh read_mesh (const fs::path& path) {
    Input f (path);
    auto nv = f.take<std::uint32_t> (), ni = f.take<std::uint32_t> ();
    constexpr std::size_t record = offsetof (render::Vertex, lit);
    static_assert (record == 36);
    f.require (8ull + nv * record + ni * 4ull);
    if (!nv || !ni || ni % 3)
      throw std::runtime_error ("Invalid survey triangles");
    std::vector<std::byte> packed (nv * record);
    f.read (packed.data (), packed.size ());
    render::IndexedMesh mesh;
    mesh.vertices.resize (nv);
    mesh.indices.resize (ni);
    f.read (mesh.indices.data (), 4ull * ni);
    if (*std::max_element (mesh.indices.begin (), mesh.indices.end ()) >= nv)
      throw std::runtime_error ("Invalid survey index");
    for (std::size_t i = 0; i < nv; ++i) {
      auto& v = mesh.vertices[i];
      std::memcpy (&v.px, packed.data () + i * record, record);
      v.lit = 1;
      v.fogged = 1;
    }
    render::DrawState state;
    state.cull = false;
    mesh.runs.push_back ({ state, nullptr, 0, ni });
    return mesh;
  }
}
