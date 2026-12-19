#include "survey.hh"
#include "plot.hh"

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

  bool Segment::touches (plan_position_t p, meters_t radius) const {
    const auto d = plan_value (b - a), rel = plan_value (p - a);
    const auto t =
      std::clamp (dot (d, rel) / std::max (dot (d, d), 1e-8f), 0.f, 1.f);
    return length (rel - d * t) * u::m < radius;
  }

  bool Fitting::contains (plan_position_t p) const {
    const auto along = plan_value (axis.b - axis.a);
    const auto delta = plan_value (p - axis.a);
    const auto extent = dot (delta, along);
    return extent >= 0.f && extent <= dot (along, along) &&
           axis.touches (p, depth / 2);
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
        !(g.spacing > 0.f * u::m))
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
    auto [a, b] = solid.axis;
    const auto d = b - a;
    auto offset = plan_displacement (-z_of (d), x_of (d)) *
                  scalar_value (solid.depth / (2 * length (d)));
    walls.push_back ({ a + offset, b + offset });
    walls.push_back ({ a - offset, b - offset });
    walls.push_back ({ a - offset, a + offset });
    walls.push_back ({ b - offset, b + offset });
  }

  Survey Survey::load (const fs::path& dir) {
    if (fs::exists (dir / "plot.txt")) {
      if (fs::exists (dir / "survey.txt"))
        throw std::runtime_error ("Choose either plot.txt or survey.txt");
      return read_plot (dir);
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
    s.gate = point_from (f);
    s.rear = point_from (f);
    int count;
    if (!(f >> count) || count < 3 || count > 10000)
      throw std::runtime_error ("Invalid cadastral outline");
    for (int i = 0; i < count; ++i)
      s.parcel.push_back (point_from (f));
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

  ParcelBounds Survey::bounds () const {
    if (parcel.empty ())
      throw std::invalid_argument ("Missing parcel outline");
    auto lo = parcel.front (), hi = lo;
    for (auto v : parcel) {
      lo = plan_position (std::min (x_of (lo), x_of (v)),
                          std::min (z_of (lo), z_of (v)));
      hi = plan_position (std::max (x_of (hi), x_of (v)),
                          std::max (z_of (hi), z_of (v)));
    }
    return { lo, hi };
  }

  square_meters_t Survey::area () const {
    if (parcel.size () < 3)
      return {};
    // Subtract a local origin first to keep small outlying plots accurate.
    const auto origin = parcel.front ();
    auto a = parcel.back () - origin;
    square_meters_t twice {};
    for (auto v : parcel) {
      auto b = v - origin;
      twice += x_of (a) * z_of (b) - z_of (a) * x_of (b);
      a = b;
    }
    return abs (twice) / 2;
  }

  bool Survey::contains (plan_position_t at) const {
    bool inside = false;
    auto b = plan_value (parcel.back ());
    auto p = plan_value (at);
    for (auto q : parcel) {
      auto a = plan_value (q);
      if ((a.z () > p.z ()) != (b.z () > p.z ()) &&
          p.x () <
            a.x () + (p.z () - a.z ()) * (b.x () - a.x ()) / (b.z () - a.z ()))
        inside = !inside;
      b = a;
    }
    return inside;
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
    if (length (at - gate) > 1.65f * u::m) {
      auto prev = parcel.back ();
      for (auto p : parcel) {
        if (Segment { prev, p }.touches (at, radius))
          return false;
        prev = p;
      }
    }
    return true;
  }

  std::vector<Triangle> Survey::roofs () const {
    if (local_plot ()) {
      std::vector<Triangle> triangles;
      const auto mesh = plot_buildings (*this);
      for (size_t i = 0; i < mesh.indices.size (); i += 3) {
        Triangle t;
        for (int j = 0; j < 3; ++j) {
          const auto& v = mesh.vertices[mesh.indices[i + j]];
          t[j] = Vec3 (v.px, v.py, v.pz);
        }
        triangles.push_back (t);
      }
      return triangles;
    }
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
