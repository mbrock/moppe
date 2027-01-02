#ifndef MOPPE_GAME_BUS_RENDER_HH
#define MOPPE_GAME_BUS_RENDER_HH

// The bus line as drawn (game/bus.hh): each stop's sign and shelter, the
// buses where the timetable has them, and over the stop nearest the eye
// its board -- its name and how long till the next bus.

#include <moppe/game/bus.hh>
#include <moppe/game/car_render.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>
#include <moppe/render/text.hh>
#include <moppe/shared/game_clock.hh>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  // What a stop's board says of `due`: "Bus in 4 min", "Bus here".
  [[nodiscard]] std::string bus_due_words (const BusDue& due,
                                           const std::string& name);

  // What stands at the stops to be walked into: the shelters' walls and
  // the signs' posts.
  [[nodiscard]] std::vector<mov::SolidBox>
  bus_stop_colliders (const BusLine& line);

  // A player riding bus `bus` in seat `seat` (bus_seat), in their
  // outfit and avatar customization, whether they are seen in it, and
  // whether their head is omitted (first-person view from the seat).
  struct BusRider {
    std::size_t bus = 0;
    std::size_t seat = 0;
    Outfit outfit = Outfit::blue_jacket;
    const AvatarCustomization* avatar = nullptr;
    bool seen = true;
    bool headless = false;
    BodyPose body {};
  };

  class BusView {
  public:
    // Bakes the stops' signs and shelters, and the bus's model.
    void rebuild (render::Renderer& renderer,
                  const BusLine& line,
                  plan_extent_t period);

    // The stops near the camera, and the buses where they are at `now`
    // (bus_model.hh), with their visible occupants.
    void draw (render::Renderer& renderer,
               const BusLine& line,
               play_time_t now,
               const position_t& camera,
               std::uint64_t motion_base,
               std::span<const BusRider> riders);
    // The same, lent to the sun's shadow.
    void cast_shadows (render::Renderer& renderer,
                       const BusLine& line,
                       play_time_t now,
                       const position_t& camera) const;

    // Warm amber dusk ceiling lantern halos inside every roadside bus shelter.
    void draw_glows (render::Renderer& renderer,
                     const position_t& camera,
                     proportion_t daylight,
                     seconds_t time) const;

    const std::vector<position_t>& shelter_lanterns () const noexcept {
      return m_shelter_lanterns;
    }

  private:
    position_t near_copy (const position_t& at, const position_t& camera) const;

    std::vector<render::MeshPtr> m_stops;
    std::vector<position_t> m_shelter_lanterns;
    std::unique_ptr<render::Font> m_font;
    render::WorldTextPtr m_stop_text;
    CarMeshes m_bus;
    render::DrawList m_occupants;
    mutable std::vector<BusPose> m_buses;
    std::array<render::MeshPtr, 2> m_doors;
    plan_extent_t m_period {};
  };
}

#endif
