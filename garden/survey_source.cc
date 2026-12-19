#include "survey_source.hh"
#include "survey_file.hh"
#include "yard.hh"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace moppe::garden {
  bool SurveySource::can_lift_roofs () const {
    return kalna || std::ranges::any_of (details, &Detail::roof);
  }

  std::string SurveySource::grid_columns () const {
    if (epsg.empty ())
      return "east_m,north_m";
    return "easting_" + epsg + ",northing_" + epsg;
  }

  std::string SurveySource::level_column (std::string quantity) const {
    quantity += "_m";
    bool space = true;
    for (char c : vertical) {
      if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
          (c >= '0' && c <= '9')) {
        if (space)
          quantity += '_';
        quantity += c;
        space = false;
      } else
        space = true;
    }
    return quantity;
  }

  std::string SurveySource::level_unit () const {
    if (vertical.empty ())
      return "m";
    return kalna ? "m LAS" : "m " + vertical;
  }

  bool survey_key (std::string_view key) {
    return !key.empty () && key.size () <= 80 &&
           key.find_first_not_of ("abcdefghijklmnopqrstuvwxyz"
                                  "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                  "0123456789_-") == key.npos;
  }

  namespace {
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
      if (file.bad ())
        throw std::runtime_error ("Cannot read " + path.string ());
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

    meters_t distance_from (std::istream& in) {
      meters_t d {};
      if (!(in >> d.numerical_value_ref_in (u::m)) ||
          !std::isfinite (meters_value (d)))
        throw std::runtime_error ("Invalid surveyed distance");
      return d;
    }

    void origin_from (std::istream& input, Survey& s) {
      auto read = [&] (Survey::coordinate_t& value) {
        auto& m = value.numerical_value_ref_in (u::m);
        return (input >> m) && std::isfinite (m);
      };
      if (!read (s.east) || !read (s.north))
        throw std::runtime_error ("Invalid survey origin");
      s.datum = distance_from (input);
    }

    // Only this adapter knows what the unversioned assets are called and
    // how to reconstruct the missing project metadata of the first study.
    void kalna (std::istream& f, Survey& s) {
      auto& source = s.source;
      source.kalna = true;
      source.grids = { "plot", "local", "blocks", "region" };
      source.horizontal = "LKS-92 TM";
      source.epsg = "3059";
      source.vertical = "LAS-2000.5";
      source.credit = "VZD   /   GEO Rīga   /   LĢIA   /   "
                      "GeoMop   /   DJI   /   Polycam   /   site notes";
      std::string name;
      std::getline (f, name);
      origin_from (f, s);
      degrees_t latitude {}, longitude {}, bearing {};
      auto angle = [&] (degrees_t& value, degrees_t limit) {
        if (!(f >> value.numerical_value_ref_in (u::deg)) ||
            !(abs (value) <= limit))
          throw std::runtime_error ("Invalid survey location");
      };
      angle (latitude, 90.f * u::deg);
      angle (longitude, 180.f * u::deg);
      angle (bearing, 180.f * u::deg);
      const auto gate = point_from (f);
      s.rear = point_from (f);
      int count;
      if (!(f >> count) || count < 3 || count > 10000)
        throw std::runtime_error ("Invalid cadastral outline");
      std::vector<plan_position_t> corners;
      for (int i = 0; i < count; ++i)
        corners.push_back (point_from (f));
      if (!s.managed ()) {
        s.name = std::move (name);
        s.latitude = latitude;
        s.longitude = longitude;
        s.convergence = bearing;
        s.start = plan_position (1.1f, 13.2f);
        s.parcel = Parcel (std::move (corners), gate);
      }
    }

    // A vertex on the rim has two possible heights. Require both the
    // walking surface and the drawn triangles to agree across the seam.
    void check_join (const Grid& near, const Grid& far) {
      auto [l, t, r, b] = far.outside (near);
      if ((near.width - 1) % (r - l) || (near.height - 1) % (b - t))
        throw std::runtime_error ("Terrain spacing must divide the next grid");
      auto edge = [&] (int x, int z) {
        const auto v = near.vertex (x, z);
        const auto y = far.sample (plan (v));
        if (!y || abs (y_of (v) - *y) > .002f * u::m)
          throw std::runtime_error (
            "Inconsistent heights along a terrain seam");
      };
      for (int x = 0; x < near.width; ++x) {
        edge (x, 0);
        edge (x, near.height - 1);
      }
      for (int z = 1; z + 1 < near.height; ++z) {
        edge (0, z);
        edge (near.width - 1, z);
      }
    }

    void read_details (const fs::path& dir, SurveySource& source) {
      // List each layer once, in drawing order. The close study may use
      // its own atlas or share the one already uploaded for the street.
      using Detail = SurveySource::Detail;
      const Detail models[] = {
        { .file = "edging.mesh", .textured = false },
        { "places.mesh" },
        { "places-roof.mesh", true },
        { "places-cloth.mesh", false, true },
        { "places-roof-cloth.mesh", true, true },
      };
      bool textured = fs::exists (dir / "places-summer.mesh");
      for (const auto& layer : models)
        if (fs::exists (dir / layer.file)) {
          source.details.push_back (layer);
          textured |= layer.textured;
        }
      if (!textured)
        return;
      if (fs::exists (dir / "places.rgb"))
        source.atlas = "places";
      else if (!source.kalna && fs::exists (dir / "street.rgb"))
        source.atlas = "street";
      else
        throw std::runtime_error ("Missing survey detail texture");
    }

    void manifest (std::istream& f, Survey& s) {
      auto& source = s.source;
      std::string line;
      std::set<std::string> seen;
      std::set<std::string> used { "aerial", "drone",  "lawn", "street",
                                   "facade", "places", "scan" };
      while (std::getline (f, line)) {
        std::istringstream row (line);
        std::string key;
        if (!(row >> key) || key.starts_with ('#'))
          continue;
        if (key != "grid" && !seen.insert (key).second)
          throw std::runtime_error ("Duplicate survey field " + key);
        if (key == "origin") {
          origin_from (row, s);
          std::string extra;
          if (row >> extra)
            throw std::runtime_error ("Unexpected survey origin field");
          continue;
        }
        std::string text;
        std::getline (row >> std::ws, text);
        text.erase (text.find_last_not_of (" \t\r") + 1);
        if (text.empty () || text.size () > 160)
          throw std::runtime_error ("Invalid survey field " + key);
        if (key == "grid") {
          std::string name = text;
          for (auto& c : name)
            if (c >= 'A' && c <= 'Z')
              c += 'a' - 'A';
          if (!survey_key (text) || source.grids.size () >= 4 ||
              !used.insert (name).second)
            throw std::runtime_error ("Invalid terrain grid " + text);
          source.grids.push_back (text);
        } else if (key == "epsg") {
          if (text.size () > 8 ||
              text.find_first_not_of ("0123456789") != std::string::npos)
            throw std::runtime_error ("Invalid projected EPSG code");
          source.epsg = text;
        } else if (key == "horizontal")
          source.horizontal = text;
        else if (key == "vertical")
          source.vertical = text;
        else if (key == "credit")
          source.credit = text;
        else if (key == "note")
          source.note = text;
        else
          throw std::runtime_error ("Unknown survey field " + key);
      }
      if (f.bad () || !seen.contains ("origin") || source.grids.empty () ||
          source.horizontal.empty () || source.vertical.empty ())
        throw std::runtime_error ("Incomplete survey reference or terrain");
    }
  }

  void read_survey (Survey& s) {
    const auto dir = s.assets ();
    if (s.managed () &&
        (!fs::is_directory (fs::symlink_status (dir.parent_path ())) ||
         !fs::is_directory (fs::symlink_status (dir)) ||
         !fs::is_regular_file (fs::symlink_status (dir / "survey.txt"))))
      throw std::runtime_error ("Missing or linked survey " +
                                s.source.revision);
    std::ifstream f (dir / "survey.txt");
    std::string header;
    std::getline (f, header);
    if (header.ends_with ('\r'))
      header.pop_back ();
    if (header == "MOPPE_GARDEN 1")
      kalna (f, s);
    else if (header == "MOPPE_SURVEY 1" && s.managed ())
      manifest (f, s);
    else
      throw std::runtime_error ("Missing or unsupported survey at " +
                                dir.string ());
    for (const auto& file : s.source.grids) {
      auto grid = Grid::read (dir / (file + ".height"));
      if (!s.ground.empty ()) {
        const auto& finer = s.ground.back ();
        if (finer.spacing > grid.spacing || !grid.sample (finer.first) ||
            !grid.sample (finer.point (finer.width - 1, finer.height - 1)))
          throw std::runtime_error ("Terrain grids must nest, finest first");
        if (!s.source.kalna)
          check_join (finer, grid);
      }
      auto [lo, hi] = std::ranges::minmax (grid.samples);
      if (!s.relief)
        s.relief.emplace (lo * u::m, hi * u::m);
      else {
        s.relief->first = std::min (s.relief->first, lo * u::m);
        s.relief->second = std::max (s.relief->second, hi * u::m);
      }
      s.ground.push_back (std::move (grid));
    }
    const auto& survey = s.ground.front ();
    if (fs::exists (dir / "turf.mask")) {
      SurveyFile turf (dir / "turf.mask");
      turf.require (survey.samples.size ());
      s.turf.resize (survey.samples.size ());
      turf.read (s.turf.data (), s.turf.size ());
      if (std::ranges::max (s.turf) > game::lawn::Cover::stubble)
        throw std::runtime_error ("Unknown grass cover");
    }
    for (auto corner : s.parcel.corners ())
      if (survey.limit (corner, 1.f * u::m) != corner)
        throw std::runtime_error (
          "Keep the outline inside the survey grid with a 1 m margin");
    s.source.aerial = fs::exists (dir / "aerial.rgb");
    s.source.drone = fs::exists (dir / "drone.rgb");
    auto add_marks = [&] (const char* file, std::vector<Mark>& into) {
      if (s.source.kalna || fs::exists (dir / file))
        for (auto& label : marks_from (dir / file))
          into.push_back (std::move (label));
    };
    add_marks ("features.txt", s.marks);
    if (fs::exists (dir / "path.txt"))
      rows (dir / "path.txt",
            [&] (std::istream& row) { s.path.push_back (point_from (row)); });
    add_marks ("landmarks.txt", s.landmarks);
    // Early survey packs left these two neighbourhood labels to the
    // viewer. New packs provide them with the rest of the geography.
    if (fs::exists (dir / "district.txt")) {
      add_marks ("district.txt", s.landmarks);
    } else if (s.source.kalna) {
      s.landmarks.push_back ({ plan_position (31, -76), "Ivana kapi" });
      s.landmarks.push_back ({ plan_position (-24, 45), "Kalna iela" });
    }
    auto check_ground = [&] (plan_position_t p) {
      if (!s.source.kalna && !s.ground.back ().sample (p))
        throw std::runtime_error ("Survey feature outside terrain");
    };
    for (auto at : s.path)
      check_ground (at);
    auto wall_from = [&] (std::istream& row) {
      Segment wall { point_from (row), point_from (row) };
      check_ground (wall.a);
      check_ground (wall.b);
      s.walls.emplace_back (wall.a, wall.b);
    };
    if (s.source.kalna || fs::exists (dir / "walls.txt"))
      rows (dir / "walls.txt", wall_from);
    if (fs::exists (dir / "catchments.txt"))
      rows (dir / "catchments.txt", [&] (std::istream& row) {
        const auto at = point_from (row);
        Building b;
        b.width = distance_from (row);
        b.depth = distance_from (row);
        b.eaves = distance_from (row);
        degrees_t angle {};
        row >> angle.numerical_value_ref_in (u::deg);
        std::getline (row >> std::ws, b.name);
        if (!(b.width > meters_t {} && b.depth > meters_t {}) ||
            !(abs (angle) <= 360.f * u::deg) || b.name.empty () ||
            !s.ground.back ().sample (at))
          throw std::runtime_error ("Invalid roof catchment");
        b.frame = game::SiteFrame::at_height (
          spatial::PlanFrame::rotated (at, angle), {});
        s.catchments.push_back (std::move (b));
      });
    if (fs::exists (dir / "places.txt")) {
      rows (dir / "places.txt", [&] (std::istream& row) {
        std::string type, name;
        row >> type;
        if (type == "wall")
          wall_from (row);
        else if (type == "door") {
          Doorway door;
          door.sill = { point_from (row), point_from (row) };
          door.floor = distance_from (row);
          door.height = distance_from (row);
          degrees_t turn {};
          row >> turn.numerical_value_ref_in (u::deg) >> door.count;
          std::getline (row >> std::ws, door.name);
          if ((door.count != 1 && door.count != 2) ||
              !(abs (turn) >= 60.f * u::deg && abs (turn) <= 165.f * u::deg) ||
              door.name.empty () || door.height < 1.f * u::m ||
              door.height > 8.f * u::m || door.width () < .35f * u::m ||
              door.width () > 4.f * u::m)
            throw std::runtime_error ("Invalid hinged door");
          check_ground (door.sill.a);
          check_ground (door.sill.b);
          door.turn = radians_t (turn);
          s.interior.doors.push_back (std::move (door));
        } else if (type == "solid" || type == "floor" || type == "room" ||
                   type == "loft" || type == "upstairs" || type == "stairs") {
          Segment axis { point_from (row), point_from (row) };
          const auto depth = distance_from (row);
          const bool slab = type == "floor" || type == "room" || type == "loft";
          const auto low = slab ? meters_t {} : distance_from (row);
          const auto high = distance_from (row);
          if (!(depth > meters_t {}) || (!slab && high <= low) ||
              length (axis.b - axis.a) < .001f * u::m)
            throw std::runtime_error ("Invalid fixed object");
          Fitting solid { axis, depth, low, high };
          for (auto v : solid.footprint ().corners ())
            check_ground (v);
          auto& home = s.interior;
          const Platform surface { solid.footprint (), high };
          if (type == "solid")
            s.add_solid (solid);
          else if (type == "upstairs")
            home.upstairs.push_back (solid);
          else if (type == "stairs") {
            if (home.stairs)
              throw std::runtime_error ("Duplicate stair");
            home.stairs = Stairs { point_from (row), point_from (row), solid };
          } else if (type == "loft") {
            if (home.loft)
              throw std::runtime_error ("Duplicate upper floor");
            home.loft = surface;
          } else {
            if (type == "room") {
              if (home.floor)
                throw std::runtime_error ("Duplicate house floor");
              home.floor = surface;
            }
            s.platforms.push_back (surface);
          }
        } else if (s.source.kalna && type == "place" && (row >> name))
          s.places.insert (name);
        else
          throw std::runtime_error ("Invalid place description");
      });
      if (s.source.kalna &&
          (s.places.empty () || !fs::exists (dir / "places.mesh") ||
           !fs::exists (dir / "places.rgb")))
        throw std::runtime_error ("Incomplete measured fittings");
    }
    const auto& home = s.interior;
    if (home.stairs || home.loft || !home.upstairs.empty ()) {
      if (!home.floor || !home.stairs || !home.loft ||
          home.loft->top < home.floor->top + 1.8f * u::m ||
          abs (home.stairs->flight.bottom - home.floor->top) > .05f * u::m ||
          abs (home.stairs->flight.top - home.loft->top) > .05f * u::m ||
          !home.floor->area.contains (home.stairs->bottom) ||
          !home.loft->area.contains (home.stairs->top))
        throw std::runtime_error ("Invalid floor or stair landing");
    }
    read_details (dir, s.source);
    if (s.source.kalna || fs::exists (dir / "trees.txt"))
      rows (dir / "trees.txt", [&] (std::istream& row) {
        auto foot = s.on_ground (point_from (row));
        const auto ht = distance_from (row), rx = distance_from (row);
        const auto rz = distance_from (row), stem = distance_from (row);
        std::string kind;
        bool local;
        if (!(row >> kind >> local) || ht <= meters_t {} || rx <= meters_t {} ||
            rz <= meters_t {} || stem <= meters_t {})
          throw std::runtime_error ("Invalid tree");
        s.trees.push_back ({ foot, ht, rx, rz, stem, kind, local });
      });
    if (s.source.kalna)
      load_fittings (s);
    if (std::ifstream ref (dir / "scan.txt"); ref) {
      ref >> s.scan_date;
      s.scan_focus = point_from (ref);
      if (!s.ground.back ().sample (s.scan_focus))
        throw std::runtime_error ("Scan focus outside terrain");
    }
  }

  namespace {
    // A project copy carries the active revision. Never sweep up raw
    // photographs, GIS downloads or other files from a working directory.
    template <class F>
    void survey_files (const Survey& s, F visit) {
      const auto dir = s.assets ();
      auto file = [&] (const std::string& name, bool required = false) {
        const auto path = dir / name;
        const auto status = fs::symlink_status (path);
        if (!required && !fs::exists (status))
          return;
        if (!fs::is_regular_file (status))
          throw std::runtime_error ("Missing or linked survey file " + name);
        visit (path);
      };
      file ("survey.txt", true);
      for (const auto& grid : s.source.grids) {
        file (grid + ".height", true);
        file (grid + ".rgb", s.source.kalna);
        if (s.source.kalna)
          file (grid + ".mesh", true);
      }
      for (auto name : { "features.txt",
                         "landmarks.txt",
                         "walls.txt",
                         "trees.txt",
                         "street.mesh",
                         "district.mesh",
                         "skyline.mesh",
                         "roofs.bin" })
        file (name, s.source.kalna);
      for (auto name : { "lawn.rgb",
                         "turf.mask",
                         "grass.mesh",
                         "bank-leaves.mesh",
                         "bank-flowers.mesh",
                         "aerial.rgb",
                         "drone.rgb",
                         "facade.mesh",
                         "district.txt",
                         "places.txt",
                         "path.txt",
                         "catchments.txt",
                         "roof-check.csv",
                         "sources.txt" })
        file (name);
      file ("street.rgb", s.source.atlas == "street");
      file ("facade.rgb", fs::exists (dir / "facade.mesh"));
      if (!s.scan_date.empty ())
        for (auto name : { "scan.txt", "scan.mesh", "scan.rgb" })
          file (name, true);
      for (const auto& layer : s.source.details)
        file (layer.file, true);
      if (s.source.atlas == "places")
        file ("places.rgb", true);
      file ("places-summer.mesh");
      file ("inside.mesh");
      file ("loft.mesh");
      file ("loft-inside.mesh");
      int i = 0;
      for (const auto& door : s.interior.doors)
        file (door.model (i++) + ".mesh", true);
    }
  }

  void copy_survey (const Survey& s, const fs::path& site) {
    const auto to =
      site / "surveys" / (s.managed () ? s.source.revision : "original");
    fs::create_directories (to);
    survey_files (s, [&] (const fs::path& path) {
      fs::copy_file (path, to / path.filename ());
    });
  }

  void check_survey_assets (const Survey& s) {
    // Validate render-only inputs before switching the revision on disk.
    survey_files (s, [&] (const fs::path& path) {
      if (path.extension () == ".mesh")
        read_mesh (path);
      else if (path.extension () == ".rgb")
        read_photo (path);
      else if (path.filename () == "roofs.bin")
        s.imported_surfaces ();
    });
  }
}
