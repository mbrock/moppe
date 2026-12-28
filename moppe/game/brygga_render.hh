#pragma once

#include <moppe/game/places.hh>
#include <moppe/game/shore_repair.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/shared/walker_pose.hh>

namespace moppe::game {
  struct BryggaMaterials {
    const render::Texture* timber = nullptr;
    const render::Texture* stone = nullptr;
  };

  std::optional<SiteFrame> pose_plank (const ShoreRepair& state,
                                       const Jetty& pier,
                                       WalkerPose* walker,
                                       position_t eye,
                                       plan_extent_t period,
                                       const Boatyard* yard = nullptr,
                                       const mov::Boat* skiff = nullptr);
  void draw_plank (render::DrawList& dl,
                   const Jetty& pier,
                   const render::Texture* timber,
                   const SiteFrame& top,
                   bool fastened,
                   const mov::Boat* aboard = nullptr);

  // A static mesh in deck coordinates. Publish the walkable slab,
  // fittings and basal sections in the world frame at the same time.
  // The shade between the boards comes from `work` when an earlier launch
  // has traced the same pier.
  void draw_brygga (render::DrawList& dl,
                    const Jetty& pier,
                    BryggaMaterials materials,
                    std::vector<render::GroundContact>& contacts,
                    std::vector<mov::SolidBox>& floors,
                    std::vector<mov::Trunk>& obstacles,
                    std::vector<position_t>& lights,
                    WorkCache& work);
}
