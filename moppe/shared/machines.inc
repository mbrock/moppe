// Fleet order is also the companion wire order. Bump wire_version when
// changing it. Each row supplies the name, body, label and constructor
// arguments in GameSession (where world and surface are available).
MOPPE_MACHINE (bike, Vehicle, "Motocross", world.spawn_position (),
               45 * u::deg, surface, 1800 * u::N, 5.2f * u::kW, 175 * u::kg,
               mov::trail90_rig, mov::Vehicle::JetSupply::unlimited)
MOPPE_MACHINE (jeep, Car, "Jeep", surface, mov::jeep_rig)
MOPPE_MACHINE (tractor, Tractor, "Tractor", surface)
MOPPE_MACHINE (caddy, Car, "Caddy", surface, mov::caddy_rig)
MOPPE_MACHINE (helicopter, Helicopter, "Helicopter", surface)
// An 80 kg rider on a 15 kg mountain bike or a 35 kg assisted cargo bike.
MOPPE_MACHINE (mountain_bike, Vehicle, "Mountain Bike",
               mountain_bike_stand (world), 45 * u::deg, surface,
               320 * u::N, 750 * u::W, 95 * u::kg, mov::mountain_bike_rig)
MOPPE_MACHINE (boat, Boat, "Boat", surface)
MOPPE_MACHINE (long_john, Vehicle, "Long John", long_john_stand (world),
               45 * u::deg, surface, 420 * u::N, 600 * u::W, 115 * u::kg,
               mov::long_john_rig)
MOPPE_MACHINE (jet_ski, JetSki, "Jet Ski", surface)
MOPPE_MACHINE (snowmobile, Car, "Snowmobile", surface, mov::snowmobile_rig)
MOPPE_MACHINE (fire_truck, Car, "Fire Truck", surface, mov::fire_truck_rig)
MOPPE_MACHINE (pickup, Car, "Pickup", surface, mov::pickup_rig)
MOPPE_MACHINE (harvester, Car, "Forest Machine", surface, mov::harvester_rig)
MOPPE_MACHINE (rally_car, Car, "Rally Car", surface, mov::rally_car_rig)
MOPPE_MACHINE (garbage_truck, Car, "Garbage Truck", surface, mov::fire_truck_rig)
MOPPE_MACHINE (timber_truck, Car, "Timber Truck", surface, mov::fire_truck_rig)
MOPPE_MACHINE (plane, Helicopter, "Plane", surface)
MOPPE_MACHINE (monster_truck, Car, "Monster Truck", surface, mov::fire_truck_rig)
MOPPE_MACHINE (ice_cream_truck, Car, "Ice Cream Truck", surface, mov::pickup_rig)
MOPPE_MACHINE (spaceship, Helicopter, "Survey Shuttle", surface)
MOPPE_MACHINE (nasa_shuttle, Helicopter, "NASA Space Shuttle", surface,
               mov::FlightProfile::nasa_shuttle)
MOPPE_MACHINE (police_car, Car, "Police Car", surface, mov::police_car_rig)
MOPPE_MACHINE (school_bus, Car, "School Bus", surface, mov::fire_truck_rig)
MOPPE_MACHINE (crane_truck, Car, "Crane Truck", surface, mov::fire_truck_rig)
