#ifndef MOPPE_FLIGHT_TILES_HH
#define MOPPE_FLIGHT_TILES_HH

#include <moppe/terrain/domain.hh>

#include <array>
#include <cstdint>
#include <filesystem>
#include <future>
#include <optional>
#include <span>
#include <vector>

namespace moppe::flight {
  // A field is immutable and can be sampled by the streaming worker.
  terrain::ElevationField valley ();
  terrain::ElevationField load_land (const std::filesystem::path& path,
                                     std::uint64_t* world = nullptr);
  std::uint64_t world_id (std::uint64_t heights,
                          const terrain::TerrainDomain& domain);
  meters_t channel (meters_t z);

  // The finest tile spans 64 m. Each ring doubles the lattice spacing.
  // Eight tiles across, with an exact four-tile hole for the finer ring.
  inline constexpr int cells = 32;
  inline constexpr int side = cells + 1;
  inline constexpr int rings = 7;
  inline constexpr int across = 8;
  inline constexpr int capacity = across * across * rings;
  inline constexpr int cover = 64 + (rings - 1) * 48;

  struct Tile {
    int x, z, level;

    bool operator== (const Tile&) const = default;
    int slot () const;
    meters_t spacing () const;
    plan_position_t origin () const;
  };

  struct Patch {
    Tile tile;
    meters_t low, high;
  };

  // GPU storage. Each sample has an elevation, two slopes and curvature.
  // The parent is reconstructed on the exact diagonal the index list uses.
  struct Vertex {
    std::array<float, 4> fine, parent;
  };

  struct Upload {
    Patch patch;
    std::array<Vertex, side * side> vertices;
  };

  void
  sample_tile (const terrain::ElevationField& field, Tile tile, Upload& out);

  // A complete ring set remains visible while the next set's missing
  // pages are being sampled. The render thread installs the batch in one
  // command stream before drawing from any recycled GPU buffer range.
  class Tiles {
  public:
    explicit Tiles (terrain::ElevationField field);
    // Warm a fresh cover while a survey is still being displayed.
    void prime (plan_position_t eye);
    bool ready () const;
    std::span<const Upload> follow (plan_position_t eye, bool synchronous);
    std::span<const Patch> patches () const {
      return m_visible;
    }
    plan_position_t focus (plan_position_t eye) const;
    bool streaming () const {
      return m_job.valid ();
    }

  private:
    struct Centre {
      int x, z;
      bool operator== (const Centre&) const = default;
    };
    using Layout = std::array<Centre, rings>;
    static Layout layout (plan_position_t eye);
    void request (Layout layout);
    void install ();

    terrain::ElevationField m_field;
    std::optional<Layout> m_current;
    Layout m_next;
    std::vector<Tile> m_wanted;
    std::vector<Patch> m_visible;
    std::array<std::optional<Patch>, capacity> m_cache;
    std::vector<Upload> m_uploads;
    std::future<std::vector<Upload>> m_job;
  };
}

#endif
