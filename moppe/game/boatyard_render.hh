#pragma once

#include <moppe/game/boatyard.hh>
#include <moppe/game/brygga_render.hh>

namespace moppe::game {
  // Part of the landing mesh. Use the same pier frame, bearings and
  // lighting as the uncovered section of the walk.
  void draw_work_bay (render::DrawList& dl,
                      const Boatyard& yard,
                      BryggaMaterials materials,
                      const render::Texture* roof,
                      std::vector<render::GroundContact>& contacts,
                      std::vector<mov::SolidBox>& boxes,
                      std::vector<position_t>& lights);

  // A wayside market uses the same joinery and sheet sizes.
  void draw_market_bay (render::DrawList& dl,
                        const SiteFrame& site,
                        const carpentry::WorkBay& bay,
                        BryggaMaterials materials,
                        const render::Texture* roof,
                        std::vector<render::GroundContact>& contacts,
                        std::vector<mov::SolidBox>& boxes,
                        std::vector<position_t>& lights);
}
