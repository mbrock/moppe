#ifndef MOPPE_MOV_TRUNK_FIELD_HH
#define MOPPE_MOV_TRUNK_FIELD_HH

#include <moppe/gfx/math.hh>

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <box3d/id.h>
#include <nxt/function-ref.hpp>

struct b3MeshData;
struct b3ShapeDef;

namespace moppe {
  namespace mov {
    // One tree trunk as a collider: a capsule from its root along its axis.
    struct Trunk {
      static constexpr std::uint32_t no_tree = ~std::uint32_t { 0 };
      position_t root {};  // on the ground
      direction_t axis {}; // the way it grows
      meters_t height {};  // collidable length along the axis
      meters_t radius {};
      // How far up from the root it stands bare, before its first
      // branches; nothing collides with this.
      meters_t clear {};
      // Index into the forest instance list when this obstacle is a harvestable
      // tree (`no_tree` for boulders, walls, and posts), plus its species id.
      std::uint32_t tree_index = no_tree;
      std::uint8_t species = 0;
      // Preserve the individual's identity through the two windows.
      // Its seed selects the same variant and turn as the visible tree.
      std::uint32_t tree_seed = 0;

      // The point `up` along the axis from the root.
      position_t point (meters_t up) const {
        return root + quantity_cast<isq::position_vector> (along (axis, up));
      }
    };

    // An oriented solid box collider (walls, lintels, roofs, floor slabs).
    struct SolidBox {
      position_t center {};
      direction_t x_axis = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
      direction_t y_axis = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      direction_t z_axis = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
      spatial_extent_t half_extents {};
      // True for drivable/walkable floor decks (added to the ground body in
      // GroundPatch with ground friction); false for walls, piers, and roofs.
      bool walkable_floor = false;
    };

    // The result of pushing a vertical capsule out of nearby trunks.
    struct TrunkContact {
      bool hit = false;
      displacement_t push {}; // resolves the penetration
      direction_t normal {};  // averaged contact normal, away from the trunks
    };

    // One collision plane between a capsule mover and an obstacle, in the
    // mover's frame: moving by `delta` keeps clear while
    // dot (normal, delta) >= depth, so a positive depth is penetration.
    struct MoverPlane {
      direction_t normal {};
      meters_t depth {};
    };

    // The first obstacle met by a sphere swept straight down.
    struct GroundHit {
      bool hit = false;
      position_t point {};   // the contact on the obstacle
      direction_t normal {}; // away from the obstacle
    };

    // A step's read-only view of the streamed scenery and live machine
    // shapes. Borrowed worlds must not be stepped or rebuilt during a query.
    class MoverScene {
    public:
      MoverScene (const MoverScene* scenery, b3WorldId machines)
          : m_scenery (scenery ? scenery->m_scenery : b3_nullWorldId),
            m_machines (machines) {}

      void collide_mover (const position_t& origin,
                          const displacement_t& centre1,
                          const displacement_t& centre2,
                          meters_t radius,
                          std::vector<MoverPlane>& planes) const;

      // Only the overhead lens can pass through foreground vegetation.
      enum class Sweep { body, lens };
      // A rounded convex hull. Unlike the sliding mover, count an overlap
      // at the start (e.g. a wing just opened against a roof).
      [[nodiscard]] proportion_t
      cast_solid (position_t origin,
                  std::span<const displacement_t> hull,
                  meters_t radius,
                  displacement_t translation) const;
      [[nodiscard]] proportion_t cast_mover (const position_t& origin,
                                             const displacement_t& centre1,
                                             const displacement_t& centre2,
                                             meters_t radius,
                                             const displacement_t& translation,
                                             Sweep sweep = Sweep::body) const;

      // Ignore initial overlaps: the mover planes resolve those.
      [[nodiscard]] GroundHit cast_down (const position_t& centre,
                                         meters_t radius,
                                         meters_t distance) const;

    protected:
      MoverScene () = default;
      b3WorldId m_scenery {};

    private:
      b3WorldId m_machines {};
      void query (Sweep sweep, auto visit) const;
    };

    // The trunks of a periodic forest as Box3D static capsules. The forest is
    // far too large to keep resident, so the world holds only the trunks in
    // cells near a focus, wrapped toward it, and streams cells as the focus
    // moves. Queries use Box3D's mover planes; callers keep their own
    // dynamics and decide how a contact feels.
    class TrunkField : public MoverScene {
    public:
      TrunkField ();
      ~TrunkField ();
      TrunkField (const TrunkField&) = delete;
      TrunkField& operator= (const TrunkField&) = delete;

      // Replaces every trunk. `period` is the world's horizontal period in
      // x and z (zero for no wrap).
      void set_trunks (std::vector<Trunk> trunks, const plan_extent_t& period);

      // Appends additional obstacles into the existing cell index.
      void append_trunks (std::span<const Trunk> extra);

      // Appends oriented solid box colliders (walls, lintels, roofs, slabs).
      void append_boxes (std::span<const SolidBox> extra);

      // Replaces the boxes published under `tile_key` (a caller's key, as
      // for tile trunks) and refreshes resident cells either set touches.
      // Appended boxes and other keys' boxes stay as they are.
      void set_tile_boxes (std::uint64_t tile_key,
                           std::span<const SolidBox> boxes);

      // Local outward CCW triangles. Copies the mesh; empty spans evict it.
      void set_tile_rock (std::uint64_t key,
                          position_t origin,
                          std::span<const displacement_t> vertices,
                          std::span<const std::uint32_t> indices);

      // Replaces or installs one streamed tile's trunks (identified by an
      // arbitrary caller tile key) and refreshes any resident Box3D cells.
      void set_tile_trunks (std::uint64_t tile_key,
                            std::span<const Trunk> trunks);

      // Evicts one streamed tile's trunks and refreshes resident Box3D cells.
      void evict_tile_trunks (std::uint64_t tile_key);

      // Removes a harvested tree's trunk collider by its `tree_index` and
      // refreshes any resident cell containing it. Returns true if removed.
      bool remove_tree (std::uint32_t tree_index);

      // Streams the cells around `centre` into the collision world.
      void focus (const position_t& centre);

      // Pushes a vertical capsule (bottom and top hemisphere centres, shared
      // radius) out of the resident trunks.
      [[nodiscard]] TrunkContact collide (const position_t& bottom,
                                          const position_t& top,
                                          meters_t radius) const;

      // The trunks rooted in the cells within `reach` of `centre`, each moved
      // to its periodic copy nearest the centre, in a stable order. A world
      // that simulates bodies among the trunks takes its own copies from
      // here rather than sharing this field's streamed residency.
      [[nodiscard]] std::vector<Trunk> gather (const position_t& centre,
                                               meters_t reach) const;

      // Like gather, borrowing each periodic image for one call. Do not
      // mutate the field during the visit.
      void visit (const position_t& centre,
                  meters_t reach,
                  nxt::function_ref<void (const Trunk&)> emit) const;

      // The solid boxes rooted in the cells within `reach` of `centre`, each
      // moved to its periodic copy nearest the centre.
      [[nodiscard]] std::vector<SolidBox>
      gather_boxes (const position_t& centre, meters_t reach) const;

      // Counts changes to the boxes, so a body holding copies from
      // gather_boxes knows when to take them again.
      [[nodiscard]] std::uint64_t box_revision () const noexcept;

      // A patch copies scenery independent of focus.
      std::uint64_t revision () const noexcept;
      bool changed_since (std::uint64_t revision,
                          plan_position_t at,
                          meters_t reach) const;

      [[nodiscard]] std::size_t trunk_count () const noexcept;

      // Where the trunks stand and how thick they are, whatever order they
      // arrived in.
      [[nodiscard]] std::uint64_t digest () const;
      [[nodiscard]] std::size_t resident_cells () const noexcept;

    private:
      friend class GroundPatch;
      // Box3D borrows the mesh until the patch destroys the body.
      struct RockBody {
        b3BodyId body;
        std::shared_ptr<const b3MeshData> mesh;
      };
      void add_rocks (b3WorldId world,
                      const b3ShapeDef& shape,
                      plan_position_t at,
                      meters_t reach,
                      std::vector<RockBody>& bodies) const;

      struct Impl;
      std::unique_ptr<Impl> m_impl;
    };
  }
}

#endif
