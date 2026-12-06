#ifndef MOPPE_GAME_FLEET_RENDER_HH
#define MOPPE_GAME_FLEET_RENDER_HH

#include <moppe/game/blob_shadow.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/outfit.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <array>
#include <optional>

namespace moppe::game {
  struct AvatarCustomization;

  // Who is drawn with a machine: its driver and a passenger beside
  // them, in their outfits, optional passenger avatar customization,
  // and whether the view is from the driver's or passenger's own eyes.
  struct Riders {
    std::optional<Outfit> driver;
    std::optional<Outfit> passenger;
    const AvatarCustomization* passenger_avatar = nullptr;
    bool from_the_seat = false;
    bool passenger_headless = false;
  };
  using FleetRiders = std::array<Riders, machine_count>;

  struct FireTruckEquip;
  struct HarvesterEquip;
  struct GarbageTruckEquip;
  struct TimberTruckEquip;
  struct XWingEquip;
  struct PlaneEquip;
  struct MonsterTruckEquip;
  struct IceCreamTruckEquip;
  struct UfoEquip;
  struct NasaShuttleEquip;
  struct VehicleCustomization;

  // Where a fleet is drawn: the renderer and the draw list, the time
  // (for what sways), the rod in the helmsman's hand, and the soft
  // shadow under each machine and the ground it falls on. A fleet that
  // only casts shadows has no blobs, no riders, and no motion.
  struct FleetScene {
    render::Renderer& r;
    render::DrawList& dl;
    seconds_t time = 0.0f * u::s;
    std::optional<RodPose> rod;
    BlobShadow* blob = nullptr;
    const map::SurfaceGeometry* surface = nullptr;
    const FireTruckEquip* fire_truck = nullptr;
    const HarvesterEquip* harvester = nullptr;
    const GarbageTruckEquip* garbage_truck = nullptr;
    const TimberTruckEquip* timber_truck = nullptr;
    const XWingEquip* x_wing = nullptr;
    const PlaneEquip* plane = nullptr;
    const MonsterTruckEquip* monster_truck = nullptr;
    const IceCreamTruckEquip* ice_cream_truck = nullptr;
    const UfoEquip* ufo = nullptr;
    const NasaShuttleEquip* nasa_shuttle = nullptr;
    const VehicleCustomization* vehicle_style = nullptr;
  };

  void render_snowmobile (const FleetScene& scene,
                          const CarPose& pose,
                          const Riders& riders,
                          std::uint64_t base);

  // Draws every machine of a fleet with its riders; `owner_slot` 0 is
  // this player's fleet and 1..N are companions', so each fleet keeps its
  // own renderer motion IDs.
  void draw_fleet (const FleetScene& scene,
                   const FleetPoses& fleet,
                   const FleetRiders& riders,
                   std::uint32_t owner_slot = 0);
  // The fleet as it casts shadows.
  void cast_fleet (render::Renderer& r,
                   render::DrawList& dl,
                   const FleetPoses& fleet,
                   const FireTruckEquip* fire_truck = nullptr,
                   const HarvesterEquip* harvester = nullptr);
}

#endif
