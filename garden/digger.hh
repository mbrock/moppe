#pragma once

#include "view.hh"

#include <moppe/platform/platform.hh>
#include <moppe/shared/sand_play.hh>

#include <set>

namespace moppe::game {
  struct WalkerPose;
}

namespace moppe::garden {
  class Gardener;
  namespace panel {
    struct Paper;
  }

  // The walker stays at the side of the saddle. Only the posed figure
  // climbs aboard. Neither the planned terrain nor the hose is reloaded
  // when the rider steps off.
  class Digger {
  public:
    void load (const Survey&);
    bool available (const View&, const Inspect&, const Gardener&) const;
    bool nearby (const Gardener&) const;
    bool hit (const Frame&,
              points_t x,
              points_t y,
              const Shade& world,
              const Shade& proposed,
              Visibility) const;
    bool approach (Gardener&);
    void cancel_approach ();
    void leave ();
    void advance (seconds_t dt, const Gardener&);

    bool approaching () const {
      return m_stand.has_value ();
    }
    bool mounted () const {
      return m_stage != Stage::off;
    }
    const game::SandPlay& sand () const {
      return m_sand;
    }

    void key (platform::Key, bool down);
    void pointer (const Frame&, points_t x, points_t y);
    void lever (game::SandLever);
    void button (platform::PointerButton, bool down);
    void scroll (platform::wheel_travel_t);
    Frame camera (Frame) const;
    void pose (const Gardener&,
               seconds_t time,
               game::WalkerPose&,
               game::AvatarSkeleton&) const;
    void prepare (render::Renderer&);
    void draw (render::Renderer&, render::DrawList&, bool casting) const;
    void listen (game::Soundscape&, game::Sound) const;
    void controls (panel::Paper&, float w, float h) const;

  private:
    enum class Stage { off, mounting, seated, leaving };
    void update (game::SandLever);

    Stage m_stage = Stage::off;
    std::optional<plan_position_t> m_stand;
    game::SandPlay m_sand;
    game::KalnaSite m_kit;
    render::MeshPtr m_parked;
    proportion_t m_progress {};
    int m_side = 1;
    std::set<platform::Key> m_keys;
    std::optional<game::SandLever> m_pressed;
  };
}
