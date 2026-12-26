#ifndef MOPPE_GAME_WORLD_HH
#define MOPPE_GAME_WORLD_HH

#include <moppe/color.hh>
#include <moppe/gfx/math.hh>

#include <array>
#include <cstdint>
#include <vector>

namespace moppe {
  namespace game {
    struct Landscape {
      enum Feature { mountains, forests, snow, lakes, coast, count };
      enum Level : std::uint8_t { normal, high, low };
      std::array<Level, count> levels {};
      enum Site { town, grove, peak, lake, crater };
      struct Pin {
        Site site;
        plan_position_t at;
      };
      static constexpr unsigned capacity = 32;
      std::vector<Pin> pins;

      bool reshapes_land () const {
        return levels[mountains] || levels[coast] || levels[lakes] ||
               !pins.empty ();
      }

      meters_t snow_relief (meters_t relief) const {
        return levels[snow] == high  ? .35f * relief
               : levels[snow] == low ? 1.6f * relief
                                     : relief;
      }
    };

    // World configuration -- the port of main.cc's file-scope mutable
    // globals (map_size, resolution, water_level, fog_scale, mode
    // flags), now passed explicitly.
    struct WorldParams {
      spatial_extent_t map_size;
      int resolution;          // terrain samples per side
      meters_t water_level;    // sea level above the model zero datum
      attenuation_t fog_scale; // atmospheric attenuation per metre
      Landscape landscape;
      WorldParams ()
          : map_size (spatial_extent_in_metres (Vec3 (10000, 320, 10000))),
            resolution (4096), water_level (50 * u::m),
            fog_scale (0.0004f / u::m) {}

      position_t spawn_position () const {
        return position (Vec3 (50, 600, 50));
      }
    };

    // Per-frame shared context handed to every system.  fog_color is
    // the hidden idle()->display() channel from the GL build, made
    // explicit; the camera basis replaces GL_MODELVIEW_MATRIX
    // readback for billboards (it already includes camera shake).
    struct FrameEnv {
      DisplayColor fog_color;
      attenuation_t fog_scale;
      direction_t sun_dir; // world space, toward the sun
      position_t camera_pos;
      direction_t cam_right, cam_up, cam_forward;
      seconds_t time; // total game time (animation clock)
    };
  }
}

#endif
