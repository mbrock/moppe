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

  // A periodic sample of till. Each solid occupies distinct columns,
  // measured down to its buried face. The matrix gives up as much
  // volume between the grains as their crowns add above the datum.
  struct GroundDeposit {
    static constexpr kilograms_per_cubic_metre_t density =
      2650.f * u::kg / pow<3> (u::m);
    meters_t period, height_range;
    unsigned grains = 0;
    cubic_meters_t exposed {}, buried {};

    kilograms_t mass () const {
      return density * (exposed + buried);
    }
  };

  // The tangled leaves make a porous layer on the soil. Count its
  // envelope once where leaves overlap. The earth tile turns by (3,1)
  // over eight metres. A two-texel central difference of 127 units
  // corresponds to a grade of one in the shader.
  struct RootMat {
    static constexpr meters_t period = 8.f * u::m / 3.16227766f;
    static constexpr meters_t pitch = period / GroundDetail::size;
    static constexpr meters_t step = 2.f * pitch / 127.f;
    static constexpr kilograms_per_cubic_metre_t bulk =
      115.f * u::kg / pow<3> (u::m);
    cubic_meters_t earth {}, leaves {};

    kilograms_t dry_mass () const {
      return leaves * bulk;
    }
  };

  // One binding for both the terrain and the plants. Each periodic tile
  // owns its border through mip 6, even under trilinear filtering.
  //
  //   grain and mosaic   | soil and root mat | loose chips
  //   granite and lichen | fallen litter     | fine grains
  //
  // The right column codes height as 128 + 127 * h / height_range.
  // G and B are 128 + 63 * grade in u and v. A is 128 in the matrix,
  // varying with the exposed mineral and the shade at its foot.
  struct GroundAtlas {
    static constexpr int border = 32;
    static constexpr int stride = GroundDetail::size + 2 * border;
    static constexpr int width = 3 * stride;
    static constexpr int height = 2 * stride;
    static constexpr int levels = 7;

    std::vector<std::uint8_t> pixels;
    RootMat mat;
    GroundDeposit chips { 1.f * u::m, .024f * u::m };
    GroundDeposit fines { .25f * u::m, .006f * u::m };
  };

  GroundAtlas make_ground_atlas ();
}

#endif
