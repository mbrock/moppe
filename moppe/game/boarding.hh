#ifndef MOPPE_GAME_BOARDING_HH
#define MOPPE_GAME_BOARDING_HH

#include <moppe/game/avatar.hh>
#include <moppe/game/outfit.hh>

#include <cstdint>
#include <optional>

namespace moppe::render {
  class Renderer;
  class DrawList;
}

namespace moppe::game {
  struct WorldGround;

  // The actual riding poses, including current crank, suspension and
  // steering. Axes in world directions, origin on the machine.
  AvatarSkeleton motocross_rider (const VehiclePose& bike, seconds_t time);
  AvatarSkeleton mountain_bike_rider (const VehiclePose& bike);
  AvatarSkeleton long_john_rider (const VehiclePose& bike);
  AvatarSkeleton caddy_driver (const CarPose& car);

  // Both pedal bikes share the rhythm of the stroke. Keep the individual
  // frame, handholds, pedals and resting posture of each machine.
  void hold_cycle_bars (HoldPose& hold,
                        const VehiclePose& bike,
                        const position_t (&grip)[2]);

  Mat4 helmet_on_saddle (const VehiclePose& bike);
  Mat4 helmet_on_head (const AvatarSkeleton& k);

  // One reversible gesture between two solved poses. The side is the
  // sign of the player's offset across the machine, in its own frame.
  AvatarSkeleton pose_boarding (const AvatarSkeleton& walking,
                                const AvatarSkeleton& riding,
                                int side,
                                proportion_t progress,
                                bool cab);

  struct BoardingFigure {
    Machine machine;
    position_t origin;
    AvatarSkeleton local;
    std::optional<Mat4> helmet;
    int side;
    bool seated;
  };

  void draw_boarding (render::DrawList& dl,
                      const FleetPoses& fleet,
                      const BoardingFigure& step,
                      Outfit outfit);

  // The same rider casts through the transfer and while seated,
  // including when the view is from inside the helmet.
  void cast_rider_shadow (render::Renderer& r,
                          seconds_t time,
                          const FleetPoses& fleet,
                          Machine machine,
                          const BoardingFigure* transfer = nullptr,
                          std::uint32_t slot = 0);

  // Presentation only. Controls and physics change hands on the same
  // tick as before. Both the actor and shadow passes use this reading.
  class BoardingMotion {
  public:
    void update (FrameActors& actors,
                 play_time_t now,
                 const WorldGround* ground = nullptr,
                 bool basket = false,
                 bool wearing_pack = true);
    // Ease round from the previous on-foot view. Return true when
    // this frame needs to be composed with an adjusted camera.
    bool follow (FrameCameraReading& camera, bool chase);
    std::optional<BoardingFigure> figure;

  private:
    std::optional<Doing> m_previous;
    play_time_t m_last {};
    std::optional<WalkerPose> m_walker;
    std::optional<Machine> m_machine;
    position_t m_origin {};
    seconds_t m_approach {};
    seconds_t m_elapsed {};
    int m_side = 1;
    bool m_approaching = false;
    struct Return {
      WalkerPose from;
      seconds_t remaining;
      seconds_t duration;
    };
    std::optional<Return> m_return;
    std::optional<FrameCameraReading> m_on_foot;
    radians_t m_around {};
    proportion_t m_follow {};
  };
}

#endif
