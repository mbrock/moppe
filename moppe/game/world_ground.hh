// The active world as what stands on it reads it: the height of its
// ground, its still water, its trail and roads, and the obstacles in it.
// A view, made fresh each time from the world MoppeGame holds, so that
// what parks machines, plans the places, and drives the autopilots reads
// the world without reaching through the game.
#ifndef MOPPE_GAME_WORLD_GROUND_HH
#define MOPPE_GAME_WORLD_GROUND_HH

#include <moppe/game/camp.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/places.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/shared/snow_melt.hh>
#include <moppe/shared/world.hh>

#include <functional>

namespace moppe::game {
  struct WorldGround {
    const WorldParams& world;
    const GeneratedWorld& generated;
    const mov::TrunkField& trunks;
    meters_t land_relief = 1.0f * u::m;
    bool winter = false;
    SnowMelt snow_melt {};

    const map::SurfaceGeometry& surface () const noexcept {
      return generated.surface ();
    }

    // The world's period, the torus's extent in plan
    // (moppe/terrain/torus.hh).
    plan_extent_t period () const;

    // The ground's elevation under `at`.
    terrain::SurfaceElevation elevation (const plan_position_t& at) const;

    // Where a walker stands, including local refinement, roads,
    // built floors and ice.
    position_t on_ground (plan_position_t at, meters_t lift = {}) const;

    // The ground's elevation everywhere, for what plans on it.
    terrain::ElevationField elevation_field () const {
      return
        [g = *this] (const plan_position_t& at) { return g.elevation (at); };
    }

    // The surface of the still water over `at` (the sea's where none
    // stands there), and how deep it stands over the ground: below the
    // ground, negative.
    terrain::SurfaceElevation still_water (const plan_position_t& at) const;
    terrain::ElevationChange water_depth (const plan_position_t& at) const {
      return still_water (at) - elevation (at);
    }

    // Winter brings the freeze line down to just above sea level.
    terrain::SurfaceElevation freeze_line () const;

    // True where still standing water lies at or above the freeze line
    // and forms solid rideable lake ice.
    bool frozen_water (const plan_position_t& at) const;

    // A broad stretch of the actual collision sheet, for the map and
    // capture scripts. Empty in worlds without skateable water.
    std::optional<position_t> skating_lake () const;

    struct SkiRun {
      position_t start;
      direction_t downhill;
      meters_t length {};
    };
    // A broad, descending line near the snowmobile, without a lake or a
    // cliff under the first turn. This only finds terrain, never edits it.
    std::optional<SkiRun> ski_run (position_t snowfield) const;

    // How deeply snow covers dry ground (or snow-patched lake ice) at
    // `at` (0..1), matching the terrain shader's snow-reach: altitude, NNE-E
    // leeward drift, concave basin shelter, broad slope support, and trails.
    proportion_t snow_cover (const plan_position_t& at) const;

    // Whether a machine `room` round could stand at `at`: on dry ground
    // well above any water, no steeper across that than `relief`, and with
    // no trunk or boulder within reach.
    bool open (const plan_position_t& at, meters_t room, meters_t relief) const;

    // The nearest open ground that also passes the caller's test.
    // Fall back to the requested point when none lies within reach.
    plan_position_t
    open_near (const plan_position_t& want,
               meters_t room,
               meters_t relief,
               meters_t search = 30.0f * u::m,
               const std::function<bool (plan_position_t)>& accept = {}) const;

    // Whether something `reach` round stands on a cart road's tread (or,
    // with `decks`, under a bridge's deck). The forest and the rocks know
    // the roads only through the coarse trail field, which a burn's snags
    // and a floodplain's trees under a bridge slip through: they stood in
    // the road, and stopped whatever rode it.
    bool on_road (const plan_position_t& at, meters_t reach, bool decks) const;

    // Where a trail cell and a point of the trail's alignment stand.
    position_t trail_cell (terrain::CellIndex cell) const;
    position_t trail_point (const plan_position_t& point) const;

    // The way the trail leaves its home base, on the level.
    direction_t trail_heading () const;
    static constexpr meters_t bike_spawn_height = 1.2f * u::m;
    // The parking spot used to lay out the base and to spawn the rider.
    position_t trail_spawn () const;

    // What the places are planned and built on.
    PlaceGround place_ground () const;
    // The triangular near-field surface used to fit built structures.
    PlaceGround structure_ground () const;
  };
}

#endif
