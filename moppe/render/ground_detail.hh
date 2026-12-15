#ifndef MOPPE_RENDER_GROUND_DETAIL_HH
#define MOPPE_RENDER_GROUND_DETAIL_HH

#include <moppe/gfx/math.hh>

#include <cstdint>
#include <vector>

namespace moppe::render {
  // The ground's detail below the terrain's own samples: one small tiling
  // RGBA8 sheet that the terrain's fragments read at several scales in
  // place of evaluating noise, so a fetch buys four lanes.
  //
  //   R    grain: four octaves of gradient noise, 8 to 64 cycles a tile
  //   G B  the slope of that relief along u and v, every octave equally
  //        steep, at a quarter of its root-mean-square a unit
  //   A    stones: a jittered cellular mosaic, each cell one flat tone
  //        between `stone_floor` and 1, rounding off over its shoulders
  //        to 0 in the seams
  //
  // This is the upper left tile of the filtered material atlas below.
  struct GroundDetail {
    // Texels a side; cells a side of the stone mosaic; the least tone a
    // stone's face has.
    static constexpr int size = 512, cells = 32;
    static constexpr proportion_t stone_floor = 0.4f * proportion[one];
    // The slope lanes' unit: a stored 1 is this many root-mean-squares.
    static constexpr scale_factor_t slope_range = 4.0f * scale_factor[one];

    std::vector<std::uint8_t> pixels; // size * size * 4, rows of RGBA
  };

  GroundDetail make_ground_detail ();

  // One binding for both the terrain and the plants. Each periodic tile
  // owns its border through mip 6, even under trilinear filtering.
  //
  //   grain and stone mosaic | soil height, slopes and root mat
  //   granite and lichen     | birch leaves, straw, chips and contact shade
  struct GroundAtlas {
    static constexpr int border = 32;
    static constexpr int stride = GroundDetail::size + 2 * border;
    static constexpr int size = 2 * stride;
    static constexpr int levels = 7;

    std::vector<std::uint8_t> pixels;
  };

  GroundAtlas make_ground_atlas ();
}

#endif
