#ifndef MOPPE_GAME_BOAT_RENDER_HH
#define MOPPE_GAME_BOAT_RENDER_HH

#include <moppe/color.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/outfit.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <utility>

namespace moppe::game {
  struct AvatarCustomization;

  // The boat (models/boat.blend) as baked meshes drawn through the
  // renderer: the hull, the long-tail swung and tipped about its pivot,
  // and the propeller turning on the end of its shaft. A helmsman, given
  // their outfit, sits on the after seat with a hand on the tiller,
  // skinned into the frame's draw list. Given a `rod` (game/fishing.hh),
  // the helmsman fishes with it, and it is drawn even without them, as
  // seen through their eyes; `time` keeps its float bobbing. Someone
  // riding along, given their outfit, sits on the fore seat.
  void render_boat (render::Renderer& r,
                    render::DrawList& dl,
                    const BoatPose& boat,
                    std::optional<Outfit> helmsman,
                    uint64_t motion_base,
                    const std::optional<RodPose>& rod = std::nullopt,
                    seconds_t time = 0.0f * u::s,
                    std::optional<Outfit> passenger = std::nullopt,
                    const AvatarCustomization* passenger_avatar = nullptr,
                    bool passenger_headless = false,
                    const BodyPose& vitals = {});

  // Where the boat's stern passed and how fast, kept a few seconds so
  // that its wake can be drawn spreading behind it on the water.
  struct WakeMark {
    position_t stern;   // on the water, under the transom
    direction_t across; // level, to port
    speed_t speed = 0.0f * u::m / u::s;
    seconds_t time = 0.0f * u::s;
    // How much foam there is here, so that it lies in patches.
    proportion_t foam = 1.0f * proportion[one];
  };

  class BoatWake {
  public:
    struct Scratch {
      std::vector<direction_t> path_across;
      std::vector<proportion_t> faded;
      std::vector<position_t> centers;
      std::vector<meters_t> half_widths;
      std::vector<direction_t> arm_across;
    };

    static constexpr seconds_t lasts = 7.0f * u::s;
    // Marks the stern at `time` if it has moved on and is under way in
    // water `depth` deep.
    void follow (const BoatPose& boat,
                 meters_t water_level,
                 meters_t depth,
                 seconds_t time);
    void clear () {
      m_marks.clear ();
    }
    // The two arms of the wake spreading at the Kelvin angle and the
    // churned water between them behind the propeller, fading with age;
    // `light` dims the foam with the day. `level` is the water's surface
    // at a place now, which the wake lies on as the waves pass under it.
    void draw (render::DrawList& dl,
               seconds_t time,
               proportion_t light,
               const std::function<meters_t (const position_t&)>& level,
               Scratch* scratch = nullptr) const;

  private:
    std::deque<WakeMark> m_marks;
  };

  // The boats' wakes, ours and every companion's (their jet skis' too):
  // each laid behind its craft as it goes, on the water's `level`, over
  // the `ground`, and drawn over the water.
  class BoatWakes {
  public:
    struct PeerCraft {
      std::uint64_t player = 0;
      BoatPose boat;
      JetSkiPose jet_ski;
    };

    void clear () {
      m_boat.clear ();
      m_jet_ski.clear ();
      m_ferry.clear ();
      m_peers.clear ();
      m_dl.clear ();
    }

    // `ferry` is the passenger ferry, when she is in sight.
    void draw (render::Renderer& r,
               const BoatPose& boat,
               const JetSkiPose& jet_ski,
               const std::optional<BoatPose>& ferry,
               std::span<const PeerCraft> peers,
               const std::function<meters_t (const position_t&)>& level,
               const std::function<meters_t (const position_t&)>& ground,
               seconds_t time,
               proportion_t daylight);

  private:
    BoatWake m_boat;
    BoatWake m_jet_ski;
    BoatWake m_ferry;
    std::map<std::uint64_t, std::pair<BoatWake, BoatWake>> m_peers;
    BoatWake::Scratch m_scratch;
    render::DrawList m_dl;
  };
}

#endif
