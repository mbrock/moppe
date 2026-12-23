#pragma once

#include <moppe/mov/trunk_field.hh>
#include <moppe/shared/indoor_room.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/shared/yard.hh>

#include <span>
#include <vector>

namespace moppe::game {
  // Step centres are on their upper face. Drawing and collision share
  // the exact run, rise and turn at the bottom of the river steps.
  struct PierTread {
    RigaFrame top;
    meters_t width, depth;
    int boards;
    bool handrail;
  };

  // A measured yard can supply its own hose and walking obstacles for
  // a complete assembly. The procedural world uses the stock set.
  struct SurveySolids {
    bool platforms = false;
    bool kitchen = false;
  };

  struct RigaWalkways {
    std::vector<PierTread> treads;
    std::size_t river_treads = 0;
    std::vector<mov::SolidBox> boxes;
    std::optional<YardPlay> published;

    void sync (mov::TrunkField& field,
               std::uint64_t key,
               const RigaSites&,
               const YardPlay&,
               plan_extent_t);

    // A survey can supply the four independently levelled bed frames.
    void build (const RigaSites& sites,
                const PlaceGround& land,
                std::span<const mov::SolidBox> beds = {},
                SurveySolids survey = {});
    // Raised decks are boxes, never part of the ground height field.
    // Pick their top faces before the terrain beneath the pointer.
    std::optional<meters_t> hit (const RigaSites& sites,
                                 plan_extent_t period,
                                 position_t eye,
                                 direction_t ray,
                                 meters_t range) const;
  };

  RigaFrame treehouse_frame (const FukusimaSite& site);

  // The terrain search cannot distinguish two floors above each other
  // or follow a gangway over deep water. Join it to the raised path at
  // its landward end. As in LocalRoute, the next waypoint is last.
  struct RigaPassage {
    std::vector<position_t> path;
    std::optional<position_t> approach;
    bool leaving = false;
  };
  RigaPassage riga_passage (const RigaSites& sites,
                            plan_extent_t period,
                            position_t from,
                            position_t to);

  void add_riga_rooms (const RigaSites& sites, std::vector<IndoorRoom>& rooms);
}
