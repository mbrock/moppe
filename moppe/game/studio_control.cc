#include <moppe/environment.hh>
#include <moppe/game/game.hh>
#include <moppe/game/place_kind.hh>
#include <moppe/game/studio_control.hh>
#include <moppe/game/world_audit.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/platform/platform.hh>
#include <moppe/shared/walker.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#define MOPPE_STUDIO_POSIX 1
#else
#define MOPPE_STUDIO_POSIX 0
#endif

namespace moppe::game {
  namespace studio {
    struct JsonValue {
      enum class Kind { Null, Bool, Number, String };
      Kind kind = Kind::Null;
      bool b = false;
      double n = 0.0;
      std::string s;
    };

    using JsonObject = std::unordered_map<std::string, JsonValue>;

    void skip_ws (std::string_view sv, std::size_t& i) {
      while (i < sv.size () &&
             (sv[i] == ' ' || sv[i] == '\t' || sv[i] == '\r' || sv[i] == '\n'))
        ++i;
    }

    std::optional<std::string> parse_string (std::string_view sv,
                                             std::size_t& i) {
      skip_ws (sv, i);
      if (i >= sv.size () || sv[i] != '"')
        return std::nullopt;
      ++i;
      std::string out;
      while (i < sv.size () && sv[i] != '"') {
        if (sv[i] == '\\' && i + 1 < sv.size ()) {
          ++i;
          switch (sv[i]) {
          case '"':
          case '\\':
          case '/':
            out.push_back (sv[i]);
            break;
          case 'n':
            out.push_back ('\n');
            break;
          case 't':
            out.push_back ('\t');
            break;
          case 'r':
            out.push_back ('\r');
            break;
          case 'b':
            out.push_back ('\b');
            break;
          case 'f':
            out.push_back ('\f');
            break;
          default:
            out.push_back (sv[i]);
            break;
          }
        } else {
          out.push_back (sv[i]);
        }
        ++i;
      }
      if (i >= sv.size () || sv[i] != '"')
        return std::nullopt;
      ++i;
      return out;
    }

    // Flat JSON object parser sufficient for studio RPC commands.
    std::optional<JsonObject> parse_object (std::string_view sv) {
      std::size_t i = 0;
      skip_ws (sv, i);
      if (i >= sv.size () || sv[i] != '{')
        return std::nullopt;
      ++i;
      JsonObject obj;
      while (i < sv.size ()) {
        skip_ws (sv, i);
        if (i < sv.size () && sv[i] == '}') {
          ++i;
          skip_ws (sv, i);
          if (i != sv.size ())
            return std::nullopt;
          return obj;
        }
        const auto key = parse_string (sv, i);
        if (!key)
          return std::nullopt;
        skip_ws (sv, i);
        if (i >= sv.size () || sv[i] != ':')
          return std::nullopt;
        ++i;
        skip_ws (sv, i);
        if (i >= sv.size ())
          return std::nullopt;
        JsonValue val;
        if (sv[i] == '"') {
          const auto s = parse_string (sv, i);
          if (!s)
            return std::nullopt;
          val.kind = JsonValue::Kind::String;
          val.s = *s;
        } else if (sv.substr (i, 4) == "true") {
          val.kind = JsonValue::Kind::Bool;
          val.b = true;
          i += 4;
        } else if (sv.substr (i, 5) == "false") {
          val.kind = JsonValue::Kind::Bool;
          val.b = false;
          i += 5;
        } else if (sv.substr (i, 4) == "null") {
          val.kind = JsonValue::Kind::Null;
          i += 4;
        } else {
          const std::size_t start = i;
          while (i < sv.size () && sv[i] != ',' && sv[i] != '}' &&
                 sv[i] != ' ' && sv[i] != '\t' && sv[i] != '\r' &&
                 sv[i] != '\n')
            ++i;
          std::string tok (sv.substr (start, i - start));
          char* end = nullptr;
          const double d = std::strtod (tok.c_str (), &end);
          if (!end || end == tok.c_str () || *end != '\0' || !std::isfinite (d))
            return std::nullopt;
          val.kind = JsonValue::Kind::Number;
          val.n = d;
        }
        obj.emplace (*key, std::move (val));
        skip_ws (sv, i);
        if (i < sv.size () && sv[i] == ',') {
          ++i;
          continue;
        }
        if (i < sv.size () && sv[i] == '}') {
          ++i;
          skip_ws (sv, i);
          if (i != sv.size ())
            return std::nullopt;
          return obj;
        }
        return std::nullopt;
      }
      return std::nullopt;
    }

    std::string json_escape (std::string_view sv) {
      std::string out;
      out.reserve (sv.size () + 4);
      out.push_back ('"');
      for (const char c : sv) {
        switch (c) {
        case '"':
          out += "\\\"";
          break;
        case '\\':
          out += "\\\\";
          break;
        case '\n':
          out += "\\n";
          break;
        case '\r':
          out += "\\r";
          break;
        case '\t':
          out += "\\t";
          break;
        case '\b':
          out += "\\b";
          break;
        case '\f':
          out += "\\f";
          break;
        default: {
          const auto uc = static_cast<unsigned char> (c);
          if (uc >= 0x20) {
            out.push_back (c);
          } else {
            char buf[7];
            std::snprintf (buf, sizeof (buf), "\\u%04x", uc);
            out += buf;
          }
          break;
        }
        }
      }
      out.push_back ('"');
      return out;
    }

    std::optional<std::string> get_str (const JsonObject& obj,
                                        const char* key) {
      const auto it = obj.find (key);
      if (it == obj.end () || it->second.kind != JsonValue::Kind::String)
        return std::nullopt;
      return it->second.s;
    }

    std::optional<double> get_num (const JsonObject& obj, const char* key) {
      const auto it = obj.find (key);
      if (it == obj.end () || it->second.kind != JsonValue::Kind::Number)
        return std::nullopt;
      return it->second.n;
    }

    std::optional<bool> get_bool (const JsonObject& obj, const char* key) {
      const auto it = obj.find (key);
      if (it == obj.end () || it->second.kind != JsonValue::Kind::Bool)
        return std::nullopt;
      return it->second.b;
    }

    constexpr double rad_to_deg = 180.0 / std::numbers::pi_v<double>;
    constexpr double deg_to_rad = std::numbers::pi_v<double> / 180.0;

    meters_t wrap_delta (meters_t d, meters_t period) {
      if (period <= 0.0f * u::m)
        return d;
      const float r = (d / period).numerical_value_in (one);
      meters_t w = d - period * std::floor (r);
      if (w > 0.5f * period)
        w -= period;
      return w;
    }

    struct SiteReading {
      meters_t ground {};
      meters_t coarse_ground {};
      bool refined = false;
      meters_t water {};
      meters_t depth {};
      meters_t above_sea {};
      degrees_t slope_deg {};
      Vec3 normal { 0.0f, 1.0f, 0.0f };
      proportion_t forest {};
      proportion_t spruce {};
      proportion_t pine {};
      proportion_t birch {};
      proportion_t moisture {};
      proportion_t snow {};
      proportion_t bedrock {}, alvar {}, recovery {}, grazing {};
      bool sun_visible = true;
      meters_t sun_hit_distance {};
    };

    std::string stand_beside_road (const GeneratedWorld& world,
                                   const ForestLandscape& forest,
                                   plan_position_t at,
                                   meters_t reach) {
      constexpr std::array<meters_t, 7> edges { 0.0f * u::m,  3.0f * u::m,
                                                8.0f * u::m,  15.0f * u::m,
                                                30.0f * u::m, 60.0f * u::m,
                                                1e6f * u::m };
      struct Band {
        square_meters_t area {};
        std::size_t stems = 0;
        std::size_t tall = 0;
        map::ForestCover cover {};
        std::size_t samples = 0;
      };
      std::array<Band, edges.size ()> bands {};
      const auto band_at = [&] (plan_position_t p) -> Band& {
        const auto road = world.road_surface ().nearest (p);
        const meters_t margin =
          road.found ? abs (road.across) - road.half_width - road.shoulder
                     : terrain::RoadSurface::reach;
        std::size_t i = 0;
        while (i + 1 < edges.size () && margin >= edges[i])
          ++i;
        return bands[i];
      };
      constexpr meters_t step = 2.0f * u::m;
      for (meters_t z = -reach; z <= reach; z += step)
        for (meters_t x = -reach; x <= reach; x += step) {
          if (x * x + z * z > reach * reach)
            continue;
          const plan_position_t p = at + plan_displacement (x, z);
          Band& band = band_at (p);
          band.area += step * step;
          band.cover +=
            world.reading<map::forest_cover> (at_height (p, 0.0f * u::m));
          ++band.samples;
        }
      for (const mov::Trunk& tree :
           forest.gather_trunks (at_height (at, 0.0f * u::m), reach)) {
        if (tree.tree_index == mov::Trunk::no_tree)
          continue;
        const plan_displacement_t off = plan (tree.root) - at;
        if (x_of (off) * x_of (off) + z_of (off) * z_of (off) > reach * reach)
          continue;
        Band& band = band_at (plan (tree.root));
        ++band.stems;
        band.tall += tree.height > 8.0f * u::m;
      }
      std::ostringstream os;
      os << std::fixed << std::setprecision (2) << "{\"ok\":true,\"bands\":[";
      for (std::size_t i = 0; i < bands.size (); ++i) {
        const Band& band = bands[i];
        const double hectares = meters_value (band.area / u::m) / 1e4;
        os << (i ? "," : "") << "{\"to_m\":" << meters_value (edges[i])
           << ",\"hectares\":" << hectares << ",\"stems\":" << band.stems
           << ",\"stems_per_ha\":" << (hectares > 0 ? band.stems / hectares : 0)
           << ",\"tall_per_ha\":" << (hectares > 0 ? band.tall / hectares : 0)
           << ",\"cover\":"
           << (band.samples
                 ? band.cover.numerical_value_in (one) / float (band.samples)
                 : 0.0f)
           << "}";
      }
      os << "]}";
      return os.str ();
    }

    SiteReading sample_site (const MoppeGame& game,
                             plan_position_t at,
                             const direction_t& sun_dir) {
      const GeneratedWorld& gw = game.generated_world ();
      const map::SurfaceGeometry& surf = gw.surface ();
      const position_t pos3 = at_height (at, 0.0f * u::m);
      const auto* cache = mov::attached_refinement (surf);
      const auto fine = cache ? cache->snapshot () : nullptr;
      const auto refined = fine ? fine->sample_height (at) : std::nullopt;
      const terrain::SurfaceElevation coarse =
        spatial::sample<terrain::surface_elevation> (surf, pos3);
      const meters_t sea = game.world ().water_level;
      const meters_t ground_m =
        terrain::surface_elevation_value (refined.value_or (coarse)) * u::m;
      // Dry water sheets store the coarse ground, not a lake above a
      // newly refined hollow. Use the same wetness test as the walker.
      const meters_t water_m =
        still_water_at (game.world (), surf, gw.water_view (), pos3);
      const auto normal = refined ? fine->sample_normal (at) : std::nullopt;
      const map::SurfaceNormal sn =
        normal.value_or (map::ground_normal_at (surf, pos3));
      const Vec3 n = sn.numerical_value_in (one);
      const degrees_t slope =
        static_cast<float> (std::acos (std::clamp (n[1], 0.0f, 1.0f)) *
                            rad_to_deg) *
        u::deg;

      SiteReading r;
      r.ground = ground_m;
      r.coarse_ground = terrain::surface_elevation_value (coarse) * u::m;
      r.refined = refined.has_value ();
      r.water = std::max (ground_m, water_m);
      r.depth = std::max (0.0f * u::m, water_m - ground_m);
      r.above_sea = ground_m - sea;
      r.normal = n;
      r.slope_deg = slope;
      r.forest = gw.reading<map::forest_cover> (pos3).numerical_value_in (one) *
                 proportion[one];
      r.spruce =
        gw.reading<map::spruce_abundance> (pos3).numerical_value_in (one) *
        proportion[one];
      r.pine = gw.reading<map::pine_abundance> (pos3).numerical_value_in (one) *
               proportion[one];
      r.birch =
        gw.reading<map::birch_abundance> (pos3).numerical_value_in (one) *
        proportion[one];
      r.moisture =
        gw.reading<map::surface_moisture> (pos3).numerical_value_in (one) *
        proportion[one];
      const auto share = [&]<typename Field> (Field) {
        return gw.reading<Field {}> (pos3).numerical_value_in (one) *
               proportion[one];
      };
      r.bedrock = share (map::bedrock_exposure);
      r.alvar = share (map::alvar_abundance);
      r.recovery = share (map::stand_recovery);
      r.grazing = share (map::grazing_pressure);
      r.snow = gw.reading<map::snow_support> (pos3).numerical_value_in (one) *
               proportion[one];

      // Raymarch terrain silhouette along the live sun vector to determine
      // whether direct sunlight hits this site (1.7 m eye height).
      const Vec3 sd = direction_value (sun_dir);
      const meters_t eye_y = std::max (r.ground, r.water) + 1.7f * u::m;
      r.sun_visible = sd[1] > 0.0f;
      if (r.sun_visible) {
        const meters_t sx = x_of (at);
        const meters_t sz = z_of (at);
        for (int step = 1; step <= 48; ++step) {
          const meters_t d = static_cast<float> (step * step) * 1.4f * u::m;
          const meters_t px = sx + d * sd[0];
          const meters_t pz = sz + d * sd[2];
          const meters_t py = eye_y + d * sd[1];
          const auto p = plan_position (px, pz);
          const auto sample = fine ? fine->sample_height (p) : std::nullopt;
          const meters_t h =
            terrain::surface_elevation_value (
              sample ? *sample
                     : spatial::sample<terrain::surface_elevation> (
                         surf, at_height (p, 0.f * u::m))) *
            u::m;
          if (h > py + 0.5f * u::m) {
            r.sun_visible = false;
            r.sun_hit_distance = d;
            break;
          }
        }
      }
      return r;
    }

    void write_site_fields (std::ostringstream& os, const SiteReading& s) {
      os << std::fixed << std::setprecision (2)
         << "\"ground_m\":" << meters_value (s.ground)
         << ",\"coarse_ground_m\":" << meters_value (s.coarse_ground)
         << ",\"refined\":" << (s.refined ? "true" : "false")
         << ",\"water_m\":" << meters_value (s.water)
         << ",\"water_depth_m\":" << meters_value (s.depth)
         << ",\"above_sea_m\":" << meters_value (s.above_sea)
         << ",\"slope_deg\":" << s.slope_deg.numerical_value_in (u::deg)
         << std::setprecision (3) << ",\"normal\":[" << s.normal[0] << ","
         << s.normal[1] << "," << s.normal[2] << "]"
         << ",\"forest_cover\":" << s.forest.numerical_value_in (one)
         << ",\"spruce\":" << s.spruce.numerical_value_in (one)
         << ",\"pine\":" << s.pine.numerical_value_in (one)
         << ",\"birch\":" << s.birch.numerical_value_in (one)
         << ",\"moisture\":" << s.moisture.numerical_value_in (one)
         << ",\"bedrock\":" << s.bedrock.numerical_value_in (one)
         << ",\"alvar\":" << s.alvar.numerical_value_in (one)
         << ",\"recovery\":" << s.recovery.numerical_value_in (one)
         << ",\"grazing\":" << s.grazing.numerical_value_in (one)
         << ",\"snow\":" << s.snow.numerical_value_in (one)
         << ",\"sun_visible\":" << (s.sun_visible ? "true" : "false")
         << std::setprecision (1)
         << ",\"sun_hit_dist_m\":" << meters_value (s.sun_hit_distance);
    }

    plan_position_t cell_plan (const terrain::TerrainDomain& dom,
                               std::size_t cell) {
      const terrain::TerrainIndex idx = dom.index (cell);
      return plan_position (static_cast<float> (idx.column) * dom.spacing_x (),
                            static_cast<float> (idx.row) * dom.spacing_z ());
    }

    const char* camera_mode_name (CamMode m) {
      switch (m) {
      case CAM_CHASE:
        return "chase";
      case CAM_FRONT:
        return "front";
      case CAM_HELMET:
        return "fpv";
      }
      return "unknown";
    }

    direction_t dir_from_angles (degrees_t heading_deg, degrees_t pitch_deg) {
      const double h = heading_deg.numerical_value_in (u::deg) * deg_to_rad;
      const double p =
        std::clamp (pitch_deg.numerical_value_in (u::deg), -88.0f, 88.0f) *
        deg_to_rad;
      const double cp = std::cos (p);
      return unit_direction (Vec3 (static_cast<float> (std::sin (h) * cp),
                                   static_cast<float> (std::sin (p)),
                                   static_cast<float> (std::cos (h) * cp)));
    }

    Mat4 look_at_matrix (const position_t& eye, const direction_t& forward) {
      const Vec3 e = position_value (eye);
      const Vec3 f = direction_value (forward);
      Vec3 up (0.0f, 1.0f, 0.0f);
      if (std::abs (dot (f, up)) > 0.99f)
        up = Vec3 (0.0f, 0.0f, 1.0f);
      return Mat4::look_at (e, e + f, up);
    }

#if MOPPE_STUDIO_POSIX
    void send_reply_and_close (int fd, const std::string& json_line) {
      if (fd < 0)
        return;
      std::string wire = json_line;
      if (wire.empty () || wire.back () != '\n')
        wire.push_back ('\n');
      int send_flags = 0;
#ifdef MSG_NOSIGNAL
      send_flags |= MSG_NOSIGNAL;
#endif
      std::size_t sent = 0;
      while (sent < wire.size ()) {
        const ssize_t n =
          ::send (fd, wire.data () + sent, wire.size () - sent, send_flags);
        if (n < 0) {
          if (errno == EINTR)
            continue;
          break;
        }
        if (n == 0)
          break;
        sent += static_cast<std::size_t> (n);
      }
      ::close (fd);
    }
#endif
  }

  StudioControl::~StudioControl () {
#if MOPPE_STUDIO_POSIX
    if (m_pending_shot && m_pending_shot->client_fd >= 0)
      ::close (m_pending_shot->client_fd);
    if (m_listen_fd >= 0)
      ::close (m_listen_fd);
    if (!m_socket_path.empty ())
      ::unlink (m_socket_path.c_str ());
#endif
  }

  void StudioControl::start (bool interactive_default) {
#if MOPPE_STUDIO_POSIX
    if (m_listen_fd >= 0)
      return;
    const char* env = moppe::environment ("MOPPE_STUDIO");
    std::string path;
    if (env) {
      const std::string_view sv (env);
      if (sv.empty () || sv == "0" || sv == "off" || sv == "false")
        return;
      path = (sv == "1" || sv == "on" || sv == "true")
               ? std::string ("/tmp/moppe-studio.sock")
               : std::string (sv);
    } else if (interactive_default) {
      path = "/tmp/moppe-studio.sock";
    } else {
      return;
    }

    const int fd = ::socket (AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
      return;
    ::fcntl (fd, F_SETFL, O_NONBLOCK);
    ::unlink (path.c_str ());
    sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    if (path.size () >= sizeof (addr.sun_path)) {
      ::close (fd);
      return;
    }
    std::strncpy (addr.sun_path, path.c_str (), sizeof (addr.sun_path) - 1);
    if (::bind (fd, reinterpret_cast<sockaddr*> (&addr), sizeof (addr)) != 0 ||
        ::listen (fd, 8) != 0) {
      ::close (fd);
      return;
    }
    m_listen_fd = fd;
    m_socket_path = std::move (path);
    std::cerr << "moppe: studio control listening on " << m_socket_path << "\n";
#else
    (void)interactive_default;
#endif
  }

  void StudioControl::apply_view (FrameViewInput& input) const {
    if (!m_camera)
      return;
    input.selected_camera = m_camera->reading;
    input.scene = FrameSceneMode::Gameplay;
    input.capture_field_of_view = m_camera->reading.field_of_view;
    input.hide_hud = m_camera->hide_hud;
    input.hide_player = m_camera->hide_player;
    if (m_camera->dof)
      input.override_depth_of_field = *m_camera->dof;
  }

  void StudioControl::before_frame (render::Renderer& renderer) {
    if (!m_pending_shot || m_pending_shot->dispatched)
      return;
    if (m_pending_shot->settle_frames > 0) {
      --m_pending_shot->settle_frames;
      return;
    }
    renderer.request_screenshot (m_pending_shot->path);
    m_pending_shot->dispatched = true;
  }

  std::string StudioControl::build_state_json (const MoppeGame& game) const {
    using namespace studio;
    const bool director_camera = m_camera.has_value ();
    const bool hide_hud = m_camera ? m_camera->hide_hud : false;
    const bool hide_player = m_camera ? m_camera->hide_player : false;
    const FrameView fv =
      compose_frame_view (game.frame_view_input (16.0f / 10.0f));
    const Vec3 cam_p = position_value (fv.camera.position);
    const Vec3 cam_f = direction_value (fv.camera.forward);
    const Vec3 sub_p = position_value (fv.hud.subject_position);
    const Vec3 sun_d = direction_value (fv.lighting.sun_direction);
    const degrees_t cam_heading =
      static_cast<float> (std::atan2 (cam_f[0], cam_f[2]) * rad_to_deg) *
      u::deg;
    const degrees_t cam_pitch =
      static_cast<float> (std::asin (std::clamp (cam_f[1], -1.0f, 1.0f)) *
                          rad_to_deg) *
      u::deg;
    const degrees_t sun_az =
      static_cast<float> (std::atan2 (sun_d[0], sun_d[2]) * rad_to_deg) *
      u::deg;
    const degrees_t sun_el =
      static_cast<float> (std::asin (std::clamp (sun_d[1], -1.0f, 1.0f)) *
                          rad_to_deg) *
      u::deg;
    const SiteReading cam_site =
      sample_site (game,
                   plan_position (cam_p[0] * u::m, cam_p[2] * u::m),
                   fv.lighting.sun_direction);
    const SiteReading player_site =
      sample_site (game,
                   plan_position (sub_p[0] * u::m, sub_p[2] * u::m),
                   fv.lighting.sun_direction);
    quantity<si::hour, double> clock_hour =
      std::fmod (hours_since_midnight (game.logic ().m_day_hours), 24.0) *
      si::hour;
    if (clock_hour < 0.0 * si::hour)
      clock_hour += 24.0 * si::hour;

    std::ostringstream os;
    os << std::fixed << std::setprecision (2) << "{\"ok\":true,\"ready\":true"
       << ",\"world\":{\"seed\":" << game.recipe ().seed ().value
       << ",\"extent_x_m\":" << extent_value (game.world ().map_size)[0]
       << ",\"extent_z_m\":" << extent_value (game.world ().map_size)[2]
       << ",\"sea_level_m\":" << meters_value (game.world ().water_level)
       << ",\"highest_above_sea_m\":"
       << game.m_heads_up.map.highest_above_sea ().numerical_value_in (u::m)
       << "}"
       << ",\"camera\":{\"pos\":[" << cam_p[0] << "," << cam_p[1] << ","
       << cam_p[2] << "],\"forward\":[" << std::setprecision (4) << cam_f[0]
       << "," << cam_f[1] << "," << cam_f[2] << "]" << std::setprecision (2)
       << ",\"heading_deg\":" << cam_heading.numerical_value_in (u::deg)
       << ",\"pitch_deg\":" << cam_pitch.numerical_value_in (u::deg)
       << ",\"fov_deg\":" << fv.camera.field_of_view.numerical_value_in (u::deg)
       << ",\"mode\":"
       << json_escape (camera_mode_name (game.logic ().m_cam_mode))
       << ",\"director\":" << (director_camera ? "true" : "false")
       << ",\"hide_hud\":" << (hide_hud ? "true" : "false")
       << ",\"hide_player\":" << (hide_player ? "true" : "false")
       << ",\"dof_focus_m\":" << meters_value (fv.depth_of_field.focus_distance)
       << ",\"dof_blur_pt\":" << points_value (fv.depth_of_field.max_blur)
       << ",\"dof_near\":"
       << fv.depth_of_field.near_strength.numerical_value_in (one)
       << ",\"dof_far\":"
       << fv.depth_of_field.far_strength.numerical_value_in (one)
       << ",\"motion_blur\":" << fv.motion_blur_amount.numerical_value_in (one)
       << "}"
       << ",\"player\":{\"pos\":[" << sub_p[0] << "," << sub_p[1] << ","
       << sub_p[2]
       << "],\"speed_kmh\":" << fv.hud.speed.numerical_value_in (u::km / u::h)
       << ",\"on_foot\":" << (fv.hud.on_foot ? "true" : "false") << "}";
    // Expose an actual pressure section for ground-level inspections.
    // The camera can return to it after the rider has stepped off.
    const auto marks = game.logic ().m_tyre_trace.marks ();
    if (!marks.empty ()) {
      const auto peak = [] (const auto& mark) {
        return std::max (mark.entry.depth, mark.exit.depth);
      };
      const auto& deepest = *std::ranges::max_element (marks, {}, peak);
      const auto& recent = marks.back ();
      const auto& span = marks[marks.size () / 2];
      os << ",\"tyre\":{\"segments\":" << marks.size ()
         << ",\"width_mm\":" << meters_value (span.half_width) * 2000
         << ",\"peak_mm\":" << meters_value (peak (deepest)) * 1000
         << ",\"depth_mm\":" << meters_value (span.exit.depth) * 1000
         << ",\"berm_mm\":" << meters_value (span.exit.berm) * 1000
         << ",\"from\":[" << meters_value (x_of (span.from)) << ","
         << meters_value (z_of (span.from)) << "],\"to\":["
         << meters_value (x_of (span.to)) << ","
         << meters_value (z_of (span.to)) << "],\"last\":["
         << meters_value (x_of (recent.to)) << ","
         << meters_value (z_of (recent.to)) << "]}";
    }
    const auto& p = game.m_point;
    const auto& ride = p.paused ? p.paused : p.road;
    if (ride && ride->route) {
      os << ",\"ride\":{\"name\":" << json_escape (ride->route->name)
         << ",\"paused\":" << (p.paused ? "true" : "false")
         << ",\"joined\":" << (ride->joined ? "true" : "false")
         << ",\"turning\":" << (ride->turn.manoeuvring () ? "true" : "false")
         << ",\"distance_m\":" << meters_value (ride->route->distance);
      if (const auto progress = ride->readout ())
        os << ",\"remaining_m\":" << meters_value (progress->remaining);
      if (p.lead)
        os << ",\"across_m\":" << meters_value (p.lead->across)
           << ",\"cruise_kmh\":"
           << p.lead->cruise.numerical_value_in (u::km / u::h);
      os << "}";
    } else if (p.completed)
      os << ",\"arrived\":" << json_escape (p.completed->name);
    os << ",\"sky\":{\"clock_hour\":"
       << clock_hour.numerical_value_in (si::hour) << ",\"sun_direction\":["
       << std::setprecision (4) << sun_d[0] << "," << sun_d[1] << ","
       << sun_d[2] << "]" << std::setprecision (2)
       << ",\"sun_azimuth_deg\":" << sun_az.numerical_value_in (u::deg)
       << ",\"sun_elevation_deg\":" << sun_el.numerical_value_in (u::deg)
       << ",\"daylight\":" << fv.lighting.daylight.numerical_value_in (one)
       << ",\"sun_visibility\":"
       << fv.lighting.sun_visibility.numerical_value_in (one)
       << ",\"cloudiness\":" << fv.lighting.cloudiness.numerical_value_in (one)
       << ",\"mist\":" << fv.lighting.mist.numerical_value_in (one)
       << ",\"rain\":" << fv.lighting.rain.numerical_value_in (one) << "}"
       << ",\"camera_site\":{";
    write_site_fields (os, cam_site);
    os << "},\"player_site\":{";
    write_site_fields (os, player_site);
    os << "}}";
    return os.str ();
  }

  void StudioControl::on_frame_presented (MoppeGame& game) {
#if MOPPE_STUDIO_POSIX
    if (!m_pending_shot || !m_pending_shot->dispatched)
      return;
    const std::string state_json = build_state_json (game);
    std::ostringstream os;
    os << "{\"ok\":true,\"path\":" << studio::json_escape (m_pending_shot->path)
       << ",\"state\":" << state_json << "}";
    studio::send_reply_and_close (m_pending_shot->client_fd, os.str ());
    m_pending_shot.reset ();
#else
    (void)game;
#endif
  }

  void StudioControl::poll (MoppeGame& game) {
#if MOPPE_STUDIO_POSIX
    if (m_listen_fd < 0)
      return;
    // Process up to 8 queued client requests per frame without blocking.
    for (int iter = 0; iter < 8; ++iter) {
      const int cfd = ::accept (m_listen_fd, nullptr, nullptr);
      if (cfd < 0)
        break;
      // Accepted Unix sockets on macOS inherit O_NONBLOCK from m_listen_fd;
      // switch the client socket to blocking with short timeouts so replies
      // larger than the 8 KB socket buffer send in full without truncating.
      const int flags = ::fcntl (cfd, F_GETFL, 0);
      if (flags >= 0 && (flags & O_NONBLOCK) != 0)
        ::fcntl (cfd, F_SETFL, flags & ~O_NONBLOCK);
#ifdef SO_NOSIGPIPE
      const int no_sigpipe = 1;
      ::setsockopt (
        cfd, SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe, sizeof (no_sigpipe));
#endif
      timeval tv {};
      tv.tv_sec = 0;
      tv.tv_usec = 250000;
      ::setsockopt (cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof (tv));
      timeval stv {};
      stv.tv_sec = 1;
      stv.tv_usec = 0;
      ::setsockopt (cfd, SOL_SOCKET, SO_SNDTIMEO, &stv, sizeof (stv));
      std::string line;
      char buf[1024];
      while (line.size () < 32768) {
        const ssize_t n = ::recv (cfd, buf, sizeof (buf), 0);
        if (n < 0) {
          if (errno == EINTR)
            continue;
          break;
        }
        if (n == 0)
          break;
        line.append (buf, static_cast<std::size_t> (n));
        if (line.find ('\n') != std::string::npos)
          break;
      }
      if (const auto nl = line.find ('\n'); nl != std::string::npos)
        line.resize (nl);
      bool defer = false;
      const std::string reply = handle_command (game, line, cfd, defer);
      if (!defer)
        studio::send_reply_and_close (cfd, reply);
    }
#else
    (void)game;
#endif
  }

  std::string StudioControl::inspect (MoppeGame& game,
                                      const std::string& line) {
    using namespace studio;
    const auto req = parse_object (line);
    if (!req)
      return R"({"error":"expected one Studio command"})";
    for (const auto& [key, v] : *req) {
      if (v.kind == JsonValue::Kind::Number &&
          (!std::isfinite (v.n) || std::abs (v.n) > 1000000))
        return R"({"error":"invalid measurement"})";
    }
    const auto cmd = get_str (*req, "cmd").value_or ("");
    const auto kind = get_str (*req, "kind").value_or ("");
    // Bound work on the game thread. In particular, never dispatch the
    // whole-world scenic search, file exports or camera commands.
    if (cmd != "state" && cmd != "sample" &&
        !(cmd == "grid" && get_num (*req, "samples").value_or (11) <= 7) &&
        !(cmd == "stand" && get_num (*req, "reach").value_or (100) <= 40) &&
        !(cmd == "find" &&
          (kind == "places" || kind == "summits" || kind == "waterfalls")))
      return R"({"error":"unsupported or oversized inspection"})";
    bool defer = false;
    return handle_command (game, line, -1, defer);
  }

  std::string StudioControl::handle_command (MoppeGame& game,
                                             const std::string& line,
                                             int client_fd,
                                             bool& defer_reply) {
    using namespace studio;
    const auto parsed = parse_object (line);
    if (!parsed)
      return "{\"ok\":false,\"error\":\"invalid json object\"}";
    const JsonObject& req = *parsed;
    const std::string cmd = get_str (req, "cmd").value_or ("state");

    if (cmd == "ping") {
      std::ostringstream os;
      os << std::fixed << std::setprecision (1) << "{\"ok\":true,\"ready\":"
         << (game.m_ready.load () ? "true" : "false")
         << ",\"seed\":" << game.recipe ().seed ().value
         << ",\"extent_m\":" << extent_value (game.world ().map_size)[0] << "}";
      return os.str ();
    }

    if (!game.m_ready.load ())
      return "{\"ok\":false,\"error\":\"world still loading\"}";

    if (cmd == "quit") {
      platform::request_quit ();
      return "{\"ok\":true}";
    }

    if (cmd == "state")
      return build_state_json (game);

    if (cmd == "checkpoint" || cmd == "restore") {
      if (game.m_company.link || game.m_pending_multiplayer)
        return R"({"ok":false,"error":"single player only"})";
      if (cmd == "checkpoint")
        game.m_studio_checkpoint =
          std::make_unique<GameSession::State> (game.session ().state ());
      else if (game.m_studio_checkpoint) {
        game.session ().restore (*game.m_studio_checkpoint);
        game.m_teleport_cut = true;
      } else
        return R"({"ok":false,"error":"no checkpoint in this world"})";
      return build_state_json (game);
    }

    if (cmd == "ride") {
      MapSheet::Search search;
      search.append (get_str (req, "place").value_or (""));
      if (search.query.empty ())
        return "{\"ok\":false,\"error\":\"ride needs a place\"}";
      const auto match =
        search.find (game.m_heads_up.map_marks (game.hud_world (), {}));
      if (!match)
        return "{\"ok\":false,\"error\":\"no atlas match\"}";
      const auto target =
        terrain::plan (match->mark.position)
          .point_for (terrain::world_plan_origin,
                      plan (game.session ().subject_position ()),
                      game.m_heads_up.map.period ());
      game.mark_destination (target, match->mark.name);
      const auto trip = game.m_trips.current ();
      if (!trip || !trip->vehicle)
        return "{\"ok\":false,\"error\":\"take a seat first\"}";
      const auto& route = trip->plan.route;
      if (!route)
        return "{\"ok\":false,\"error\":" +
               json_escape (trip->plan.explanation ()) + "}";
      if (!get_bool (req, "preview").value_or (false) &&
          (!game.m_trips.reply (trip, TripPlanner::Answer::ride) ||
           !game.ride_to (route)))
        return "{\"ok\":false,\"error\":\"cannot start this ride\"}";
      std::ostringstream os;
      os << std::fixed << std::setprecision (2)
         << "{\"ok\":true,\"name\":" << json_escape (trip->name)
         << ",\"distance_m\":" << meters_value (route->distance)
         << ",\"walk_m\":" << meters_value (route->walk) << ",\"turns_m\":[";
      bool first = true;
      for (const auto& junction : route->junctions) {
        os << (first ? "" : ",") << meters_value (junction.distance);
        first = false;
      }
      const auto stop = plan_value (route->line.points.back ());
      os << "],\"stop\":[" << stop[0] << "," << stop[1] << "]}";
      return os.str ();
    }

    if (cmd == "sample") {
      const auto x = get_num (req, "x");
      const auto z = get_num (req, "z");
      if (!x || !z)
        return "{\"ok\":false,\"error\":\"sample requires x and z\"}";
      const direction_t sun = game.m_sky.sky ().sun;
      const SiteReading s =
        sample_site (game,
                     plan_position (static_cast<float> (*x) * u::m,
                                    static_cast<float> (*z) * u::m),
                     sun);
      std::ostringstream os;
      os << std::fixed << std::setprecision (2) << "{\"ok\":true,\"x\":" << *x
         << ",\"z\":" << *z << ",";
      write_site_fields (os, s);
      os << "}";
      return os.str ();
    }

    // How thick the wood stands beside the nearest road: stems a hectare in
    // bands of distance from the shoulder's edge.
    if (cmd == "stand") {
      const position_t here = game.session ().subject_position ();
      const plan_position_t at = plan_position (
        static_cast<float> (
          get_num (req, "x").value_or (meters_value (x_of (here)))) *
          u::m,
        static_cast<float> (
          get_num (req, "z").value_or (meters_value (z_of (here)))) *
          u::m);
      const meters_t reach =
        std::clamp (
          static_cast<float> (get_num (req, "reach").value_or (100.0)),
          20.0f,
          300.0f) *
        u::m;
      return stand_beside_road (
        game.generated_world (), game.m_forest, at, reach);
    }

    if (cmd == "grid") {
      const Vec3 sub = position_value (game.session ().subject_position ());
      const meters_t cx =
        static_cast<float> (get_num (req, "x").value_or (sub[0])) * u::m;
      const meters_t cz =
        static_cast<float> (get_num (req, "z").value_or (sub[2])) * u::m;
      const meters_t span =
        std::clamp (static_cast<float> (get_num (req, "span").value_or (400.0)),
                    20.0f,
                    80000.0f) *
        u::m;
      const int n = std::clamp (
        static_cast<int> (get_num (req, "samples").value_or (11.0)), 3, 33);
      const direction_t sun = game.m_sky.sky ().sun;
      std::ostringstream os;
      os << std::fixed << std::setprecision (2)
         << "{\"ok\":true,\"cx\":" << meters_value (cx)
         << ",\"cz\":" << meters_value (cz)
         << ",\"span_m\":" << meters_value (span) << ",\"samples\":" << n
         << ",\"cells\":[";
      bool first = true;
      for (int rz = 0; rz < n; ++rz) {
        const float tz = static_cast<float> (rz) / static_cast<float> (n - 1);
        const meters_t wz = cz + (tz - 0.5f) * span;
        for (int rx = 0; rx < n; ++rx) {
          const float tx = static_cast<float> (rx) / static_cast<float> (n - 1);
          const meters_t wx = cx + (tx - 0.5f) * span;
          const SiteReading s = sample_site (game, plan_position (wx, wz), sun);
          if (!first)
            os << ",";
          first = false;
          os << "{\"x\":" << meters_value (wx) << ",\"z\":" << meters_value (wz)
             << ",";
          write_site_fields (os, s);
          os << "}";
        }
      }
      os << "]}";
      return os.str ();
    }

    if (cmd == "find") {
      const std::string kind = get_str (req, "kind").value_or ("scenic");
      const Vec3 sub = position_value (game.session ().subject_position ());
      const meters_t nx =
        static_cast<float> (get_num (req, "near_x").value_or (sub[0])) * u::m;
      const meters_t nz =
        static_cast<float> (get_num (req, "near_z").value_or (sub[2])) * u::m;
      const int limit = std::clamp (
        static_cast<int> (get_num (req, "limit").value_or (15.0)), 1, 100);
      const meters_t px = extent_value (game.world ().map_size)[0] * u::m;
      const meters_t pz = extent_value (game.world ().map_size)[2] * u::m;
      const auto dist_to = [&] (meters_t x, meters_t z) {
        return hypot (wrap_delta (x - nx, px), wrap_delta (z - nz, pz));
      };
      const GeneratedWorld& gw = game.generated_world ();
      const terrain::TerrainDomain& dom = gw.surface ().domain ();
      const direction_t sun = game.m_sky.sky ().sun;

      if (kind == "places") {
        struct Item {
          std::string name;
          std::string kind_s;
          meters_t x {}, y {}, z {}, dist {};
        };
        std::vector<Item> items;
        const auto& places = gw.roads ().places;
        for (std::size_t i = 0; i < places.size (); ++i) {
          const auto& pl = places[i];
          const meters_t x = x_of (pl.at);
          const meters_t z = z_of (pl.at);
          const meters_t y =
            terrain::surface_elevation_value (pl.height) * u::m;
          const std::string nm =
            i < game.m_place_names.size () ? game.m_place_names[i] : "";
          items.push_back (
            { nm, place_kind (pl.kind).what, x, y, z, dist_to (x, z) });
        }
        std::ranges::sort (items, {}, &Item::dist);
        if (static_cast<int> (items.size ()) > limit)
          items.resize (static_cast<std::size_t> (limit));
        std::ostringstream os;
        os << std::fixed << std::setprecision (1)
           << "{\"ok\":true,\"kind\":\"places\",\"items\":[";
        for (std::size_t i = 0; i < items.size (); ++i) {
          if (i)
            os << ",";
          os << "{\"name\":" << json_escape (items[i].name)
             << ",\"kind\":" << json_escape (items[i].kind_s)
             << ",\"x\":" << meters_value (items[i].x)
             << ",\"y\":" << meters_value (items[i].y)
             << ",\"z\":" << meters_value (items[i].z)
             << ",\"dist_m\":" << meters_value (items[i].dist) << "}";
        }
        os << "]}";
        return os.str ();
      }

      if (kind == "summits") {
        struct Item {
          meters_t x {}, y {}, z {}, above_sea {}, dist {};
        };
        std::vector<Item> items;
        for (const auto& s : game.m_heads_up.map.summits ()) {
          const meters_t x = x_of (s.position);
          const meters_t z = z_of (s.position);
          const meters_t above = s.above_sea.numerical_value_in (u::m) * u::m;
          items.push_back (
            { x, game.world ().water_level + above, z, above, dist_to (x, z) });
        }
        std::ranges::sort (items, [&] (const Item& a, const Item& b) {
          return a.above_sea > b.above_sea;
        });
        if (static_cast<int> (items.size ()) > limit)
          items.resize (static_cast<std::size_t> (limit));
        std::ostringstream os;
        os << std::fixed << std::setprecision (1)
           << "{\"ok\":true,\"kind\":\"summits\",\"items\":[";
        for (std::size_t i = 0; i < items.size (); ++i) {
          if (i)
            os << ",";
          os << "{\"x\":" << meters_value (items[i].x)
             << ",\"y\":" << meters_value (items[i].y)
             << ",\"z\":" << meters_value (items[i].z)
             << ",\"above_sea_m\":" << meters_value (items[i].above_sea)
             << ",\"dist_m\":" << meters_value (items[i].dist) << "}";
        }
        os << "]}";
        return os.str ();
      }

      if (kind == "waterfalls") {
        struct Item {
          meters_t x {}, y {}, z {}, fx {}, fy {}, fz {}, drop {}, dist {};
        };
        std::vector<Item> items;
        const auto& elev =
          spatial::get<terrain::surface_elevation> (gw.surface ());
        for (const auto& wf : gw.rivers ().waterfalls) {
          const plan_position_t lp = cell_plan (dom, wf.lip_cell);
          const plan_position_t fp = cell_plan (dom, wf.foot_cell);
          items.push_back (
            { x_of (lp),
              terrain::surface_elevation_value (elev[wf.lip_cell]) * u::m,
              z_of (lp),
              x_of (fp),
              terrain::surface_elevation_value (elev[wf.foot_cell]) * u::m,
              z_of (fp),
              wf.drop,
              dist_to (x_of (lp), z_of (lp)) });
        }
        std::ranges::sort (items, [&] (const Item& a, const Item& b) {
          return a.drop > b.drop;
        });
        if (static_cast<int> (items.size ()) > limit)
          items.resize (static_cast<std::size_t> (limit));
        std::ostringstream os;
        os << std::fixed << std::setprecision (1)
           << "{\"ok\":true,\"kind\":\"waterfalls\",\"items\":[";
        for (std::size_t i = 0; i < items.size (); ++i) {
          if (i)
            os << ",";
          os << "{\"x\":" << meters_value (items[i].x)
             << ",\"y\":" << meters_value (items[i].y)
             << ",\"z\":" << meters_value (items[i].z)
             << ",\"foot_x\":" << meters_value (items[i].fx)
             << ",\"foot_y\":" << meters_value (items[i].fy)
             << ",\"foot_z\":" << meters_value (items[i].fz)
             << ",\"drop_m\":" << meters_value (items[i].drop)
             << ",\"dist_m\":" << meters_value (items[i].dist) << "}";
        }
        os << "]}";
        return os.str ();
      }

      if (kind == "rivers" || kind == "scenic") {
        struct Spot {
          std::string label;
          meters_t eye_x {}, eye_y {}, eye_z {};
          meters_t tgt_x {}, tgt_y {}, tgt_z {};
          degrees_t heading {}, pitch {};
          proportion_t score {};
          proportion_t birch {};
          proportion_t spruce {};
          meters_t water_depth {};
          bool sun_visible = false;
          meters_t dist {};
        };
        std::vector<Spot> spots;
        const Vec3 sd = direction_value (sun);

        // Scan river reaches for scenic dry woodland banks overlooking flowing
        // water with strong birch/spruce mix and appealing solar angle.
        for (const auto& reach : gw.rivers ().reaches) {
          const auto& pts = reach.alignment.points;
          if (pts.size () < 4)
            continue;
          const std::size_t stride = std::max<std::size_t> (3, pts.size () / 8);
          for (std::size_t i = 1; i + 2 < pts.size (); i += stride) {
            const plan_position_t p = pts[i].place;
            const plan_position_t p_next =
              pts[std::min (pts.size () - 1, i + 2)].place;
            const meters_t d_to_near = dist_to (x_of (p), z_of (p));
            if (get_num (req, "near_x") && d_to_near > 5000.0f * u::m)
              continue;
            const meters_t dx = wrap_delta (x_of (p_next) - x_of (p), px);
            const meters_t dz = wrap_delta (z_of (p_next) - z_of (p), pz);
            const meters_t seg_len = hypot (dx, dz);
            if (seg_len < 4.0f * u::m)
              continue;
            const float fx = (dx / seg_len).numerical_value_in (one);
            const float fz = (dz / seg_len).numerical_value_in (one);
            const float rx = -fz;
            const float rz = fx;
            const SiteReading water_s = sample_site (game, p, sun);
            if (water_s.depth < 0.25f * u::m)
              continue;
            // Probe both banks at 10 m and 16 m offset for a dry, gentle,
            // wooded vantage point looking downstream along the river bend.
            for (const float side : { -1.0f, 1.0f }) {
              for (const float bank_off : { 9.0f, 15.0f }) {
                const plan_position_t bank =
                  plan_position (x_of (p) + rx * side * bank_off * u::m,
                                 z_of (p) + rz * side * bank_off * u::m);
                const SiteReading bs = sample_site (game, bank, sun);
                if (bs.depth > 0.02f * u::m || bs.slope_deg > 22.0f * u::deg ||
                    bs.forest < 0.25f * proportion[one])
                  continue;
                const meters_t ex = x_of (bank);
                const meters_t ez = z_of (bank);
                const meters_t ey = bs.ground + 1.65f * u::m;
                const meters_t tx = x_of (p_next);
                const meters_t tz = z_of (p_next);
                const meters_t ty = water_s.water + 1.2f * u::m;
                const Vec3 to_t =
                  normalized (Vec3 (meters_value (wrap_delta (tx - ex, px)),
                                    meters_value (ty - ey),
                                    meters_value (wrap_delta (tz - ez, pz))));
                // Side-to-back lighting (~35..125 deg off sun) gives rich
                // autumn translucency and golden water reflections.
                const float sun_dot =
                  to_t[0] * sd[0] + to_t[1] * sd[1] + to_t[2] * sd[2];
                const float light_score =
                  (bs.sun_visible ? 0.35f : 0.05f) +
                  0.30f * (1.0f - std::abs (sun_dot - 0.35f));
                const float flora_score =
                  0.45f * bs.birch.numerical_value_in (one) +
                  0.35f * bs.spruce.numerical_value_in (one) +
                  0.25f * bs.forest.numerical_value_in (one);
                const float water_score =
                  std::clamp (meters_value (water_s.depth) * 0.25f, 0.1f, 0.5f);
                const proportion_t total_score =
                  std::clamp (
                    light_score + flora_score + water_score, 0.0f, 2.5f) *
                  proportion[one];
                const degrees_t hdg =
                  static_cast<float> (std::atan2 (to_t[0], to_t[2]) *
                                      rad_to_deg) *
                  u::deg;
                const degrees_t ptch =
                  static_cast<float> (
                    std::asin (std::clamp (to_t[1], -1.0f, 1.0f)) *
                    rad_to_deg) *
                  u::deg;
                spots.push_back (
                  { kind == "rivers" ? "river_bend" : "scenic_riverbank",
                    ex,
                    ey,
                    ez,
                    tx,
                    ty,
                    tz,
                    hdg,
                    ptch,
                    total_score,
                    bs.birch,
                    bs.spruce,
                    water_s.depth,
                    bs.sun_visible,
                    d_to_near });
                break;
              }
            }
          }
        }

        // Also include top waterfall overlooks in scenic mode.
        if (kind == "scenic") {
          const auto& elev =
            spatial::get<terrain::surface_elevation> (gw.surface ());
          for (const auto& wf : gw.rivers ().waterfalls) {
            if (wf.drop < 8.0f * u::m)
              continue;
            const plan_position_t lp = cell_plan (dom, wf.lip_cell);
            const plan_position_t fp = cell_plan (dom, wf.foot_cell);
            const meters_t d_near = dist_to (x_of (fp), z_of (fp));
            if (get_num (req, "near_x") && d_near > 8000.0f * u::m)
              continue;
            const meters_t dx = wrap_delta (x_of (fp) - x_of (lp), px);
            const meters_t dz = wrap_delta (z_of (fp) - z_of (lp), pz);
            const meters_t len = hypot (dx, dz);
            if (len < 1.0f * u::m)
              continue;
            const float fx = (dx / len).numerical_value_in (one);
            const float fz = (dz / len).numerical_value_in (one);
            const plan_position_t vantage =
              plan_position (x_of (fp) + fx * 26.0f * u::m - fz * 12.0f * u::m,
                             z_of (fp) + fz * 26.0f * u::m + fx * 12.0f * u::m);
            const SiteReading vs = sample_site (game, vantage, sun);
            const meters_t lip_y =
              terrain::surface_elevation_value (elev[wf.lip_cell]) * u::m;
            const meters_t foot_y =
              terrain::surface_elevation_value (elev[wf.foot_cell]) * u::m;
            const meters_t ey = std::max (vs.ground, vs.water) + 2.2f * u::m;
            const meters_t ty = 0.5f * (lip_y + foot_y);
            const Vec3 to_t = normalized (Vec3 (
              meters_value (wrap_delta (x_of (lp) - x_of (vantage), px)),
              meters_value (ty - ey),
              meters_value (wrap_delta (z_of (lp) - z_of (vantage), pz))));
            const proportion_t sc =
              std::clamp (0.9f + meters_value (wf.drop) * 0.03f +
                            (vs.sun_visible ? 0.3f : 0.0f),
                          0.0f,
                          2.5f) *
              proportion[one];
            spots.push_back (
              { "waterfall_overlook",
                x_of (vantage),
                ey,
                z_of (vantage),
                x_of (lp),
                ty,
                z_of (lp),
                static_cast<float> (std::atan2 (to_t[0], to_t[2]) *
                                    rad_to_deg) *
                  u::deg,
                static_cast<float> (
                  std::asin (std::clamp (to_t[1], -1.0f, 1.0f)) * rad_to_deg) *
                  u::deg,
                sc,
                vs.birch,
                vs.spruce,
                wf.drop,
                vs.sun_visible,
                d_near });
          }
        }

        std::ranges::sort (spots, [&] (const Spot& a, const Spot& b) {
          return a.score > b.score;
        });
        // Keep spatial diversity so results aren't clustered on one bend.
        std::vector<Spot> picked;
        for (const Spot& s : spots) {
          bool too_close = false;
          for (const Spot& kept : picked) {
            if (hypot (wrap_delta (s.eye_x - kept.eye_x, px),
                       wrap_delta (s.eye_z - kept.eye_z, pz)) < 120.0f * u::m) {
              too_close = true;
              break;
            }
          }
          if (!too_close) {
            picked.push_back (s);
            if (static_cast<int> (picked.size ()) >= limit)
              break;
          }
        }
        std::ostringstream os;
        os << std::fixed << std::setprecision (2)
           << "{\"ok\":true,\"kind\":" << json_escape (kind) << ",\"items\":[";
        for (std::size_t i = 0; i < picked.size (); ++i) {
          if (i)
            os << ",";
          const Spot& s = picked[i];
          os << "{\"label\":" << json_escape (s.label) << ",\"eye\":["
             << meters_value (s.eye_x) << "," << meters_value (s.eye_y) << ","
             << meters_value (s.eye_z) << "]"
             << ",\"target\":[" << meters_value (s.tgt_x) << ","
             << meters_value (s.tgt_y) << "," << meters_value (s.tgt_z) << "]"
             << ",\"heading_deg\":" << s.heading.numerical_value_in (u::deg)
             << ",\"pitch_deg\":" << s.pitch.numerical_value_in (u::deg)
             << ",\"score\":" << s.score.numerical_value_in (one)
             << ",\"birch\":" << s.birch.numerical_value_in (one)
             << ",\"spruce\":" << s.spruce.numerical_value_in (one)
             << ",\"water_depth_m\":" << meters_value (s.water_depth)
             << ",\"sun_visible\":" << (s.sun_visible ? "true" : "false")
             << ",\"dist_m\":" << meters_value (s.dist) << "}";
        }
        os << "]}";
        return os.str ();
      }

      return "{\"ok\":false,\"error\":\"unknown find kind\"}";
    }

    if (cmd == "sky") {
      if (const auto w = get_str (req, "weather")) {
        if (*w == "auto" || *w == "changing")
          game.m_sky.set_weather_override (std::nullopt);
        else if (const auto sk = sky_kind_named (*w))
          game.m_sky.set_weather_override (*sk);
        else
          return "{\"ok\":false,\"error\":\"unknown weather kind\"}";
      }
      if (const auto h = get_num (req, "clock_hour")) {
        const bool freeze = get_bool (req, "freeze").value_or (true);
        game.m_sky.set_clock_hour (
          game.logic (),
          std::clamp (static_cast<float> (*h), 0.0f, 24.0f) * si::hour,
          freeze);
      }
      std::optional<proportion_t> mist_ov;
      std::optional<cloud_cover_t> clouds_ov;
      std::optional<scale_factor_t> rain_ov;
      if (const auto m = get_num (req, "mist"))
        mist_ov =
          std::clamp (static_cast<float> (*m), 0.0f, 1.0f) * proportion[one];
      if (const auto c = get_num (req, "clouds"))
        clouds_ov =
          std::clamp (static_cast<float> (*c), 0.0f, 1.0f) * cloud_cover[one];
      if (const auto r = get_num (req, "rain"))
        rain_ov =
          std::clamp (static_cast<float> (*r), 0.0f, 2.5f) * scale_factor[one];
      std::optional<proportion_t> wetness_ov;
      if (const auto w = get_num (req, "wetness"))
        wetness_ov =
          std::clamp (static_cast<float> (*w), 0.0f, 1.0f) * proportion[one];
      if (mist_ov || clouds_ov || rain_ov || wetness_ov ||
          get_bool (req, "clear_overrides").value_or (false))
        game.m_sky.set_atmosphere_override (
          mist_ov, clouds_ov, rain_ov, wetness_ov);
      const seconds_t total_time = seconds (
        static_cast<float> (seconds_into_play (game.logic ().m_total_time)));
      game.update_sky (total_time);
      game.update_frame_flare ();
      return build_state_json (game);
    }

    if (cmd == "teleport") {
      const auto x = get_num (req, "x");
      const auto z = get_num (req, "z");
      if (!x || !z)
        return "{\"ok\":false,\"error\":\"teleport requires x and z\"}";
      const plan_position_t dest = plan_position (
        static_cast<float> (*x) * u::m, static_cast<float> (*z) * u::m);
      game.m_opening.stop ();
      m_camera.reset ();
      game.travel_to (dest);
      if (const auto hdg = get_num (req, "heading_deg")) {
        const direction_t fwd =
          dir_from_angles (static_cast<float> (*hdg) * u::deg, 0.0f * u::deg);
        game.session ().walker ().spawn (game.session ().walker ().position (),
                                         fwd);
      }
      if (const auto ptch = get_num (req, "pitch_deg")) {
        game.logic ().m_look_pitch =
          static_cast<float> (std::clamp (*ptch, -80.0, 80.0) * deg_to_rad) *
          inclination[u::rad];
      }
      game.session ().settle_camera (game.surface ());
      game.m_teleport_cut = true;
      return build_state_json (game);
    }

    if (cmd == "camera") {
      if (get_bool (req, "release").value_or (false)) {
        m_camera.reset ();
        game.m_teleport_cut = true;
        return build_state_json (game);
      }
      if (const auto mode = get_str (req, "mode")) {
        game.m_opening.stop ();
        if (*mode == "fpv") {
          game.logic ().m_cam_mode = CAM_HELMET;
          game.logic ().m_foot_cam = CAM_HELMET;
          m_camera.reset ();
        } else if (*mode == "chase") {
          game.logic ().m_cam_mode = CAM_CHASE;
          m_camera.reset ();
        } else if (*mode == "front") {
          game.logic ().m_cam_mode = CAM_FRONT;
          m_camera.reset ();
        } else if (*mode == "map_whole") {
          game.m_heads_up.map.show (MapSheet::View::Whole);
        } else if (*mode == "map_near") {
          game.m_heads_up.map.show (MapSheet::View::Near);
        } else if (*mode == "map_closed") {
          game.close_map_search ();
          game.m_heads_up.map.show (MapSheet::View::Closed);
        } else {
          return "{\"ok\":false,\"error\":\"unknown camera mode\"}";
        }
        game.m_teleport_cut = true;
        return build_state_json (game);
      }

      game.m_opening.stop ();
      CameraOverride next = m_camera.value_or (CameraOverride {
        .reading = {
          .position = game.session ().camera ().position (),
          .forward = game.session ().camera ().forward (),
          .view = game.session ().camera ().view_matrix (),
          .field_of_view = 62.0f * u::deg,
        },
        .hide_hud = true,
        .hide_player = true,
      });

      meters_t eye_x = x_of (next.reading.position);
      meters_t eye_y = y_of (next.reading.position);
      meters_t eye_z = z_of (next.reading.position);
      const bool has_xz = get_num (req, "eye_x") || get_num (req, "eye_z");
      if (const auto ex = get_num (req, "eye_x"))
        eye_x = static_cast<float> (*ex) * u::m;
      if (const auto ez = get_num (req, "eye_z"))
        eye_z = static_cast<float> (*ez) * u::m;
      if (const auto ey = get_num (req, "eye_y")) {
        eye_y = static_cast<float> (*ey) * u::m;
      } else if (const auto ag = get_num (req, "above_ground"); ag || has_xz) {
        // A far cut can replace the coarse ground under a low camera
        // before its very first frame. Land on the same refined tile
        // and road section as a walker arriving here. An explicit
        // eye height above still permits a look under a bridge.
        const auto at = plan_position (eye_x, eye_z);
        const auto ground = game.destination_ground (at);
        const auto floor = y_of (ground.on_ground (at));
        const auto water =
          y_of (terrain::at_elevation (at, ground.still_water (at)));
        eye_y = std::max (floor, water) +
                static_cast<float> (ag.value_or (1.75)) * u::m;
      }

      direction_t fwd = next.reading.forward;
      if (get_num (req, "target_x") && get_num (req, "target_z")) {
        const meters_t tx =
          static_cast<float> (*get_num (req, "target_x")) * u::m;
        const meters_t tz =
          static_cast<float> (*get_num (req, "target_z")) * u::m;
        meters_t ty = eye_y;
        if (const auto oy = get_num (req, "target_y")) {
          ty = static_cast<float> (*oy) * u::m;
        } else {
          const SiteReading ts =
            sample_site (game, plan_position (tx, tz), game.m_sky.sky ().sun);
          ty = std::max (ts.ground, ts.water) + 1.2f * u::m;
        }
        const meters_t px = extent_value (game.world ().map_size)[0] * u::m;
        const meters_t pz = extent_value (game.world ().map_size)[2] * u::m;
        const Vec3 delta (meters_value (wrap_delta (tx - eye_x, px)),
                          meters_value (ty - eye_y),
                          meters_value (wrap_delta (tz - eye_z, pz)));
        if (length2 (delta) > 1e-6f)
          fwd = unit_direction (normalized (delta));
      } else if (get_num (req, "heading_deg") || get_num (req, "pitch_deg")) {
        const Vec3 cur_f = direction_value (fwd);
        const degrees_t cur_h =
          static_cast<float> (std::atan2 (cur_f[0], cur_f[2]) * rad_to_deg) *
          u::deg;
        const degrees_t cur_p =
          static_cast<float> (std::asin (std::clamp (cur_f[1], -1.0f, 1.0f)) *
                              rad_to_deg) *
          u::deg;
        const degrees_t h =
          get_num (req, "heading_deg")
            ? static_cast<float> (*get_num (req, "heading_deg")) * u::deg
            : cur_h;
        const degrees_t p =
          get_num (req, "pitch_deg")
            ? static_cast<float> (*get_num (req, "pitch_deg")) * u::deg
            : cur_p;
        fwd = dir_from_angles (h, p);
      }

      if (const auto fov = get_num (req, "fov_deg"))
        next.reading.field_of_view =
          std::clamp (static_cast<float> (*fov), 15.0f, 120.0f) * u::deg;
      if (const auto hh = get_bool (req, "hide_hud"))
        next.hide_hud = *hh;
      if (const auto hp = get_bool (req, "hide_player"))
        next.hide_player = *hp;
      if (get_num (req, "dof_focus_m") || get_num (req, "dof_blur_pt") ||
          get_num (req, "dof_near") || get_num (req, "dof_far")) {
        FrameDepthOfField dof = next.dof.value_or (FrameDepthOfField {
          .focus_distance = 12.0f * u::m,
          .max_blur = 2.6f * u::pt,
          .near_strength = 0.45f * proportion[one],
          .far_strength = 0.60f * proportion[one],
        });
        if (const auto f = get_num (req, "dof_focus_m"))
          dof.focus_distance = std::max (0.5f, static_cast<float> (*f)) * u::m;
        if (const auto b = get_num (req, "dof_blur_pt"))
          dof.max_blur =
            std::clamp (static_cast<float> (*b), 0.0f, 14.0f) * u::pt;
        if (const auto nr = get_num (req, "dof_near"))
          dof.near_strength =
            std::clamp (static_cast<float> (*nr), 0.0f, 1.0f) * proportion[one];
        if (const auto fr = get_num (req, "dof_far"))
          dof.far_strength =
            std::clamp (static_cast<float> (*fr), 0.0f, 1.0f) * proportion[one];
        next.dof = dof;
      } else if (get_bool (req, "clear_dof").value_or (false)) {
        next.dof.reset ();
      }

      next.reading.position = at_height (plan_position (eye_x, eye_z), eye_y);
      next.reading.forward = fwd;
      next.reading.view = look_at_matrix (next.reading.position, fwd);
      m_camera = next;
      game.m_teleport_cut = true;
      return build_state_json (game);
    }

    if (cmd == "shot") {
      const auto path = get_str (req, "path");
      if (!path || path->empty ())
        return "{\"ok\":false,\"error\":\"shot requires path\"}";
      const std::filesystem::path p (*path);
      if (p.has_parent_path ()) {
        std::error_code ec;
        std::filesystem::create_directories (p.parent_path (), ec);
      }
      if (m_pending_shot)
        return "{\"ok\":false,\"error\":\"another shot is already in flight\"}";
      const int settle = std::clamp (
        static_cast<int> (get_num (req, "settle").value_or (8.0)), 0, 60);
      m_pending_shot = PendingShot {
        .client_fd = client_fd,
        .path = *path,
        .settle_frames = settle,
        .dispatched = false,
      };
      defer_reply = true;
      return {};
    }

    if (cmd == "export") {
      const std::string dir =
        get_str (req, "dir").value_or ("/tmp/moppe-world-export");
      std::error_code ec;
      std::filesystem::create_directories (dir, ec);
      if (ec)
        return "{\"ok\":false,\"error\":\"could not create export directory\"}";

      const GeneratedWorld& gw = game.generated_world ();
      const terrain::TerrainDomain& dom = gw.surface ().domain ();
      const auto& elev =
        spatial::get<terrain::surface_elevation> (gw.surface ());
      const direction_t sun = game.m_sky.sky ().sun;

      bool write_ok = true;

      // 1. places.jsonl
      {
        std::ofstream f (std::filesystem::path (dir) / "places.jsonl");
        f << std::fixed << std::setprecision (2);
        for (std::size_t i = 0; i < gw.roads ().places.size (); ++i) {
          const auto& pl = gw.roads ().places[i];
          const SiteReading s = sample_site (game, pl.at, sun);
          const std::string nm =
            i < game.m_place_names.size () ? game.m_place_names[i] : "";
          f << "{\"id\":" << i << ",\"name\":" << json_escape (nm)
            << ",\"kind\":" << json_escape (place_kind (pl.kind).what)
            << ",\"x\":" << meters_value (x_of (pl.at))
            << ",\"z\":" << meters_value (z_of (pl.at)) << ",";
          std::ostringstream tmp;
          write_site_fields (tmp, s);
          f << tmp.str () << "}\n";
        }
        write_ok = write_ok && static_cast<bool> (f);
      }

      // 2. summits.jsonl
      {
        std::ofstream f (std::filesystem::path (dir) / "summits.jsonl");
        f << std::fixed << std::setprecision (2);
        for (std::size_t i = 0; i < game.m_heads_up.map.summits ().size ();
             ++i) {
          const auto& sm = game.m_heads_up.map.summits ()[i];
          f << "{\"id\":" << i << ",\"x\":" << meters_value (x_of (sm.position))
            << ",\"z\":" << meters_value (z_of (sm.position))
            << ",\"above_sea_m\":" << sm.above_sea.numerical_value_in (u::m)
            << "}\n";
        }
        write_ok = write_ok && static_cast<bool> (f);
      }

      // 3. waterfalls.jsonl
      {
        std::ofstream f (std::filesystem::path (dir) / "waterfalls.jsonl");
        f << std::fixed << std::setprecision (2);
        for (std::size_t i = 0; i < gw.rivers ().waterfalls.size (); ++i) {
          const auto& wf = gw.rivers ().waterfalls[i];
          const plan_position_t lp = cell_plan (dom, wf.lip_cell);
          const plan_position_t fp = cell_plan (dom, wf.foot_cell);
          f << "{\"id\":" << i << ",\"x\":" << meters_value (x_of (lp))
            << ",\"y\":" << terrain::surface_elevation_value (elev[wf.lip_cell])
            << ",\"z\":" << meters_value (z_of (lp))
            << ",\"foot_x\":" << meters_value (x_of (fp)) << ",\"foot_y\":"
            << terrain::surface_elevation_value (elev[wf.foot_cell])
            << ",\"foot_z\":" << meters_value (z_of (fp))
            << ",\"drop_m\":" << meters_value (wf.drop) << ",\"area_km2\":"
            << (wf.contributing_area.numerical_value_in (u::m2) * 1e-6f)
            << "}\n";
        }
        write_ok = write_ok && static_cast<bool> (f);
      }

      // 4. terrain_grid.csv (whole world or region, directly queryable in
      // DuckDB).
      const int g_n = std::clamp (
        static_cast<int> (get_num (req, "grid_samples").value_or (65.0)),
        8,
        257);
      const meters_t extent_x = extent_value (game.world ().map_size)[0] * u::m;
      const meters_t extent_z = extent_value (game.world ().map_size)[2] * u::m;
      const meters_t gx =
        static_cast<float> (
          get_num (req, "grid_x").value_or (meters_value (0.5f * extent_x))) *
        u::m;
      const meters_t gz =
        static_cast<float> (
          get_num (req, "grid_z").value_or (meters_value (0.5f * extent_z))) *
        u::m;
      const meters_t gspan =
        static_cast<float> (
          get_num (req, "grid_span").value_or (meters_value (extent_x))) *
        u::m;
      {
        std::ofstream f (std::filesystem::path (dir) / "terrain_grid.csv");
        f << "x,z,ground_m,water_m,water_depth_m,above_sea_m,slope_deg,"
             "forest_cover,spruce,pine,birch,moisture,snow,sun_visible\n";
        f << std::fixed << std::setprecision (2);
        for (int rz = 0; rz < g_n; ++rz) {
          const float tz =
            static_cast<float> (rz) / static_cast<float> (g_n - 1);
          const meters_t wz = gz + (tz - 0.5f) * gspan;
          for (int rx = 0; rx < g_n; ++rx) {
            const float tx =
              static_cast<float> (rx) / static_cast<float> (g_n - 1);
            const meters_t wx = gx + (tx - 0.5f) * gspan;
            const SiteReading s =
              sample_site (game, plan_position (wx, wz), sun);
            f << meters_value (wx) << "," << meters_value (wz) << ","
              << meters_value (s.ground) << "," << meters_value (s.water) << ","
              << meters_value (s.depth) << "," << meters_value (s.above_sea)
              << "," << s.slope_deg.numerical_value_in (u::deg) << ","
              << s.forest.numerical_value_in (one) << ","
              << s.spruce.numerical_value_in (one) << ","
              << s.pine.numerical_value_in (one) << ","
              << s.birch.numerical_value_in (one) << ","
              << s.moisture.numerical_value_in (one) << ","
              << s.snow.numerical_value_in (one) << ","
              << (s.sun_visible ? 1 : 0) << "\n";
          }
        }
        write_ok = write_ok && static_cast<bool> (f);
      }

      if (!write_ok)
        return "{\"ok\":false,\"error\":\"failed writing export files\"}";

      std::ostringstream os;
      os << "{\"ok\":true,\"dir\":" << json_escape (dir)
         << ",\"tables\":[\"places.jsonl\",\"summits.jsonl\","
            "\"waterfalls.jsonl\",\"terrain_grid.csv\"]}";
      return os.str ();
    }

    if (cmd == "audit") {
      const std::size_t limit = static_cast<std::size_t> (std::clamp (
        static_cast<int> (get_num (req, "limit").value_or (25.0)), 1, 200));
      std::optional<AuditKind> filter;
      if (const auto kind_name = get_str (req, "kind")) {
        if (!kind_name->empty () && *kind_name != "all") {
          filter = parse_audit_kind (*kind_name);
          if (!filter)
            return "{\"ok\":false,\"error\":\"unknown audit kind\"}";
        }
      }
      const GeneratedWorld& world = game.generated_world ();
      const AuditReport report = audit_world (
        game.surface (), world.water_view (), world.roads (), limit, filter);
      std::ostringstream os;
      os << std::fixed << std::setprecision (2);
      os << "{\"ok\":true,\"total_defects\":" << report.total_defects ()
         << ",\"road_samples_checked\":" << report.road_samples_checked
         << ",\"water_cells_checked\":" << report.water_cells_checked
         << ",\"counts\":{";
      for (std::size_t k = 0; k < audit_kind_count; ++k) {
        if (k > 0)
          os << ",";
        os << "\"" << audit_kind_name (static_cast<AuditKind> (k))
           << "\":" << report.counts[k];
      }
      os << "},\"worst\":[";
      for (std::size_t i = 0; i < report.worst.size (); ++i) {
        if (i > 0)
          os << ",";
        const AuditFinding& f = report.worst[i];
        os << "{\"kind\":\"" << audit_kind_name (f.kind)
           << "\",\"x\":" << meters_value (x_of (f.at))
           << ",\"z\":" << meters_value (z_of (f.at))
           << ",\"severity_m\":" << meters_value (f.severity)
           << ",\"ground_m\":" << meters_value (f.ground)
           << ",\"water_m\":" << meters_value (f.water)
           << ",\"road_m\":" << meters_value (f.road)
           << ",\"road_index\":" << f.road_index << "}";
      }
      os << "]}";
      return os.str ();
    }

    return "{\"ok\":false,\"error\":\"unknown cmd\"}";
  }
}
