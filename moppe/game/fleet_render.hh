#ifndef MOPPE_GAME_FLEET_RENDER_HH
#define MOPPE_GAME_FLEET_RENDER_HH

#include <moppe/game/blob_shadow.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/outfit.hh>

#include <array>
#include <optional>

namespace moppe::game {
  struct AvatarCustomization;
  struct BoardingFigure;

  // Who is drawn with a machine: its driver and a passenger beside
  // them, in their outfits, optional passenger avatar customization,
  // and whether the view is from the driver's or passenger's own eyes.
  struct Riders {
    std::optional<Outfit> driver;
    std::optional<Outfit> passenger;
    const AvatarCustomization* passenger_avatar = nullptr;
    bool from_the_seat = false;
    bool passenger_headless = false;
    BodyPose passenger_body {};
    const BoardingFigure* boarding = nullptr;
  };
  using FleetRiders = std::array<Riders, machine_count>;

  struct FleetEquip;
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
    const FleetEquip* equip = nullptr;
    const VehicleCustomization* vehicle_style = nullptr;
    // What hangs on this fleet's line, helicopter's or crane's.
    const SlingPose* sling = nullptr;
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
                   const FleetEquip* equip = nullptr,
                   const render::ShadowCascade* cascade = nullptr,
                   bool warm_models = false);
  // Draws or casts shadows for only the NASA Space Shuttle (used on the Moon,
  // while Earth's parked fleet remains back on Earth).
  void draw_nasa_shuttle_only (const FleetScene& scene,
                               const FleetPoses& fleet,
                               const FleetRiders& riders,
                               std::uint32_t owner_slot = 0);
  void cast_nasa_shuttle_only (render::Renderer& r,
                               render::DrawList& dl,
                               const FleetPoses& fleet,
                               const FleetEquip* equip = nullptr);
}

#endif
