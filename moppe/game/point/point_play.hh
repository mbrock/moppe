#ifndef MOPPE_GAME_POINT_POINT_PLAY_HH
#define MOPPE_GAME_POINT_POINT_PLAY_HH

#include <moppe/game/adventure_camera.hh>
#include <moppe/game/cruise_camera.hh>
#include <moppe/game/doing.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/interaction.hh>
#include <moppe/game/play_director.hh>
#include <moppe/game/trail_drive.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/screen.hh>
#include <moppe/shared/local_route.hh>
#include <moppe/terrain/route_graph.hh>

#include <array>
#include <cstddef>
#include <optional>

namespace moppe::game {
  struct PointTarget {
    position_t at;
    std::optional<Subject> item;
    // A short-lived offer on a prop, e.g. a tug on the float.
    std::optional<Affordance> in_hand;
    RideTap ride = RideTap::go;
    // The prop can be clicked before it comes into reach. 'at'
    // names a place to stand beside it, never inside its collider.
    std::optional<Affordance> fixture;
    bool haul = false;
  };

  struct PointPlay {
    bool enabled = false, reel = false, cruise = false;
    bool sauna_reel = false;
    bool hola_reel = false;
    bool grill_reel = false;
    bool grab_reel = false;
    bool pending_grab = false;
    bool gripping = false;
    bool acknowledged = false;
    seconds_t grip_age {};
    std::optional<position_t> sauna_stop;
    std::size_t sauna_camera = 0;
    bool orbiting = false, hovering = false, released = false;
    bool panning = false;
    bool nozzle_down = false;
    bool clock_down = false;
    seconds_t nozzle_time {};
    bool pad = false, pad_press = false;
    control_signal_t aim_x {}, aim_y {};
    seconds_t pad_hint {};
    plan_displacement_t pan {};
    platform::PointerButton orbit_button {};
    points_t orbit_travel {};
    scale_factor_t zoom = 1.f * scale_factor[one];
    int cue = 0, cue_limit = -1;
    position_t cap {}, start {}, subject {};
    displacement_t shoulder {};
    seconds_t focusing {}, intro {};
    scale_factor_t magnification = 1.f * scale_factor[one];
    std::optional<FrameCamera> view;
    std::optional<FrameCameraReading> from_dial;
    points_t x {}, y {}, last_x {}, last_y {};
    seconds_t age {}, last_click = -1.f * u::s, idle {};
    seconds_t mouse_time {};
    points_t tap_x {}, tap_y {};
    seconds_t tap_age = 1.f * u::s;
    bool fast = false;
    RidePace pace = RidePace::cruise;
    std::optional<PointTarget> target;
    LocalRoute::Path path;
    // Presentation only. Never steer along a blend of two safe paths.
    std::array<plan_position_t, 32> preview {};
    std::optional<seconds_t> preview_time;
    bool onward = false;
    bool doorway = false;
    // The next bend of a posted walk is last, like the follower's
    // local path. Each leg runs through the live obstacle checks.
    LocalRoute::Path bends;
    bool look_ahead = false;
    LocalRoute search;
    RideBarriers walls;
    Doing mode = Doing::on_foot ();
    RouteProgress progress;
    RidePull pull;
    RideSteering steering;
    CruiseCamera vistas;
    Outlook landscape;
    seconds_t next_outlook {};
    std::optional<RoadRide> road;
    // Holding forward borrows the lane controller until the rider lets go.
    bool assisting = false;
    struct Landing {
      PostedRoute::Turnoff turnoff;
      plan_position_t park;
    };
    std::vector<Landing> stops;
    std::optional<Landing> landing;
    std::optional<RoadRide> paused;
    struct Finish {
      terrain::PlaceKind kind;
      std::string name;
      meters_t station, reach;
      position_t mark;
      std::optional<seconds_t> crossed {};
      std::optional<std::size_t> pier {};
    };
    std::optional<Finish> finish;
    // A line stays fast after dismounting, independently for each hull.
    static constexpr auto line_length = 8.f * u::m;
    std::optional<std::size_t> boat_line, ski_line;
    // The completed pin outlives steering, until the rider steps off.
    Directions::Way completed;
    struct Choice {
      render::ScreenBounds label, mark;
      meters_t station;
      std::optional<PostedRoute::Exit> exit;
      bool planned;
      bool contains (points_t x, points_t y) const {
        return label.contains (x, y) || mark.contains (x, y);
      }
    };
    std::vector<Choice> choices;
    Invitation invitation (const PlayDirector&, const RideReadout&) const;
    void accept_stop ();
    std::optional<plan_position_t> approach_stop (meters_t& range);
    void pause_trip ();
    void rejoin ();
    std::optional<RoadLead> lead;
    std::optional<RideStop> stopping;
    seconds_t exit_blocked_until {}, route_blocked_until {};
    bool braking = false, waiting = false;
    bool en_route (Doing current) const {
      return mode == current && (!path.empty () || road || search.pending ());
    }
    // The camera and destination ring follow the end of the walk,
    // even while the local planner works on an intermediate bend.
    const position_t* destination () const {
      if (path.empty () && !search.pending ())
        return nullptr;
      if (!bends.empty ())
        return &bends.front ();
      if ((search.pending () || onward) && target)
        return &target->at;
      return path.empty () ? nullptr : &path.front ();
    }
    void cancel_route () {
      from_dial.reset ();
      if (search.pending ())
        search.cancel ();
      path.clear ();
      preview_time.reset ();
      doorway = false;
      bends.clear ();
      look_ahead = false;
      pull.release ();
      road.reset ();
      assisting = false;
      stops.clear ();
      landing.reset ();
      paused.reset ();
      finish.reset ();
      choices.clear ();
      lead.reset ();
      stopping.reset ();
      progress = {};
      steering = {};
      waiting = braking = false;
      exit_blocked_until = route_blocked_until = {};
    }
  };
}

#endif
