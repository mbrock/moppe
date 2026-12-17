#ifndef MOPPE_RENDER_FLOWER_MESHES_HH
#define MOPPE_RENDER_FLOWER_MESHES_HH

#include <array>
#include <cstdint>
#include <vector>

namespace moppe::render {
  enum class FlowerSpecies : std::uint8_t {
    OxeyeDaisy = 0,
    Buttercup = 1,
    Harebell = 2,
    RedCampion = 3,
    WoodAnemone = 4,
  };

  inline constexpr std::uint32_t flower_species_count = 5;

  // Detailed and reduced index ranges reference the same vertices.
  inline constexpr auto flower_slice_count = 2 * flower_species_count;

  // The aquatic meshes share the draw and lighting of wildflowers,
  // with independent fine and reduced slices after the meadow species.
  enum class WaterPlant : std::uint8_t { Reeds, Lily, LilyInBloom };
  inline constexpr std::uint32_t water_plant_count = 3;
  inline constexpr auto woodland_start =
    flower_slice_count + 2 * water_plant_count;
  enum class Shrub : std::uint8_t {
    Bilberry,
    Lingonberry,
    Willow,
    SeaBuckthorn,
    Juniper,
    Hazel,
    DogRose
  };
  inline constexpr std::uint32_t shrub_count = 7;
  inline constexpr auto fallen_start = woodland_start + 2 * shrub_count;
  enum class Fallen : std::uint8_t { Branch, Leaves };
  // Three slices per woody species. Only the five tall ones live
  // outside the near meadow window and cast into the local sun map.
  inline constexpr auto crown_start = fallen_start + 2;
  inline constexpr auto first_tall = std::uint32_t (Shrub::Willow);
  inline constexpr auto tall_count = shrub_count - first_tall;
  inline constexpr auto botanical_slice_count = crown_start + shrub_count;

  // GPU storage-boundary vertex packed into three vec4 rows (48 bytes) for
  // direct vertex pulling across all NHAL backends:
  //   pos_part   : (x, y, z, part) -- local metres relative to ground root;
  //                part: 0=stem/leaf, 1=calyx/sepals, 2=petal, 3=disc/stamen
  //                4=pad, 5=reed leaf, 6=reed plume, 7=shrub leaf, 8=fruit
  //                9=fallen leaf
  //   norm_ao    : (nx, ny, nz, ao) -- outward unit normal and botanical AO
  //   color_flex : (r, g, b, flex) -- display-space RGB colour gradient and
  //                wind-sway flexibility in [0..1], pad rib distance, or for
  //                part 7 only, 10 bits of flex and two 7-bit leaf coordinates.
  struct FlowerVertex {
    std::array<float, 4> pos_part;
    std::array<float, 4> norm_ao;
    std::array<float, 4> color_flex;
  };
  static_assert (sizeof (FlowerVertex) == 48);

  struct FlowerMeshSlice {
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
  };

  struct FlowerMeshLibrary {
    std::vector<FlowerVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::array<FlowerMeshSlice, botanical_slice_count> slices {};
  };

  // Builds the deterministic, bit-identical library of true 3D botanical
  // Nordic wildflower meshes once at startup.
  FlowerMeshLibrary build_flower_meshes ();
}

#endif
