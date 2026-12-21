#pragma once

// A village unfolded from its own ground by tools/village-sketch, brought
// in with MOPPE_VILLAGE_PLAN. The plan says what stands where. Why it
// stands there is settled before it gets here (ideas/one-village).
#include <moppe/game/convivial_places.hh>
#include <moppe/game/places.hh>
#include <moppe/game/site_trail.hh>

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <vector>

namespace moppe::game {
  // A dry point on the bank and a sounding off it. The pier is fitted
  // between them once the trees stand.
  struct VillageBerth {
    plan_position_t bank {};
    plan_position_t water {};
  };

  struct VillageVisit {
    // The stop on the route graph whose square this replaces.
    std::size_t place {};
    std::vector<Farm> farms;
    // Lanes take a cart. Paths are only walked.
    std::vector<SiteTrail> lanes, paths;
    std::optional<PlacesPlan::Clearing> green;
    std::vector<ConvivialProp> props;
    // Level beds under the kitchen gardens. Farms bring their own pads.
    terrain::SiteEarthworks gardens;
    // In order of preference. The first that takes a pier gets it.
    std::vector<VillageBerth> berths;

    // Take the ground before the wayside planner runs, so that its
    // squares, kiosks and benches yield to what is already here.
    void claim (PlacesPlan& layout, const PlaceGround& ground) const;

    // Feet and animals have kept this ground open since the founding.
    // Heath gives way to cropped turf round the farms and on the fields.
    // The yards and the green are trodden. Once people leave, it all
    // grows back at the pace of any other opening (disturbance.cc).
    void tend (map::SurfaceReadings& readings, plan_extent_t period) const;

  private:
    friend VillageVisit read_village_plan (std::istream&,
                                           const PlaceGround&,
                                           std::uint32_t,
                                           int,
                                           const terrain::RouteGraph&);
    age_t m_left {};
    // The rooms are the yards and the green.
    std::vector<PlacesPlan::Clearing> m_fields, m_rooms;
    std::vector<PlacesPlan::Planting> m_trees;
  };

  // Reads and checks the whole plan against this world. Throws before
  // anything is placed if the ground has changed since the survey.
  VillageVisit read_village_plan (std::istream& in,
                                  const PlaceGround& ground,
                                  std::uint32_t seed,
                                  int resolution,
                                  const terrain::RouteGraph& routes);
}
