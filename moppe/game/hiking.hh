#pragma once

#include <moppe/shared/customization.hh>

namespace moppe::game {
  struct WorldGround;

  // This layer belongs to the climb. Dress and saves keep the chosen outfit.
  struct Hiking {
    static constexpr auto preset = outfit_count + 4;
    static AvatarCustomization kit (AvatarCustomization base);

    void step (const WorldGround& ground,
               position_t feet,
               velocity_t velocity,
               seconds_t dt);
    AvatarCustomization worn (const AvatarCustomization& base) const;
    proportion_t strap_pull () const;
    void choose_manually () {
      if (m_high)
        m_manual = true;
    }

  private:
    bool m_high = false;
    bool m_manual = false;
    seconds_t m_age {};
  };
}
