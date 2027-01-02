// The heads-up display over play: the HUD (hud.hh) and what it remembers
// from frame to frame, the map sheet (M), the quit question, and the
// readings of the world each frame's HUD is told.
#ifndef MOPPE_GAME_HEADS_UP_HH
#define MOPPE_GAME_HEADS_UP_HH

#include <moppe/game/action_wheel.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/downhill_clock.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/harvester_render.hh>
#include <moppe/game/hud.hh>
#include <moppe/game/map_sheet.hh>
#include <moppe/game/navigator.hh>
#include <moppe/game/phone.hh>
#include <moppe/game/programming_terminal.hh>
#include <moppe/game/rally_car_render.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/target_range.hh>
#include <moppe/game/vehicle_equip.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>

#include <cstdint>
#include <future>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  struct Companionship;
  class CustomizerScreen;
  class GameSession;
  class GeneratedWorld;
  class OpeningDirector;
  class RescueCutscene;
  class Scan;
  class Scanner;
  struct TrailheadBasePlan;
  struct WorldLayout;
  struct PlayerCustomization;
  struct SkyReading;

  std::string fry_label (const GameLogicState& logic);

  // What the HUD reads of the world and of play.
  struct SaunaSite;
  struct HudWorld {
    const GameSession& session;
    const GeneratedWorld& world;
    WorldGround ground;
    Surroundings around;
    const Companionship& company;
    const MushroomPatch& mushrooms;
    const PlacesPlan& places;
    // The bus round the loop and its stops (bus.hh).
    const BusLine& bus;
    // Fingerpost index order: road names followed by RouteGraph names.
    const std::vector<std::string>& place_names;
    position_t home_base;
    const SkyReading& sky;
    std::optional<plan_position_t> rider_home;
    const SaunaSite* sauna = nullptr;
    const Scan* scan = nullptr;
    const Scanner* point_scan = nullptr;
    bool pad_pointer = false;
    const FireTruckEquip* fire_truck = nullptr;
    const HarvesterEquip* harvester = nullptr;
    const RallyCarEquip* rally_car = nullptr;
    const CustomizerScreen* customizer = nullptr;
    const PlayerCustomization* customization = nullptr;
    std::optional<seconds_t> air_mail_time;
    const RescueCutscene* rescue_cutscene = nullptr;
    const TrailheadBasePlan* base = nullptr;
    const Phone* phone = nullptr;
    PhoneContext phone_context {};
    const ProgrammingTerminal* terminal = nullptr;
    TerminalContext terminal_context {};
    seconds_t fire_notice_age = 100.0f * u::s;
    points_t caption_top {};
    bool toboggan = false;
    const RoadRide* ride = nullptr;
    const RoadLead* lead = nullptr;
    Navigator::RideState ride_state = Navigator::RideState::normal;
    std::optional<RidePace> pace;
  };

  struct LoadingStatus;
  class HeadsUp {
  public:
    TargetRange gallery;
    void draw_survey (render::Renderer&, const LoadingStatus&);

    // The HUD over the frame, kept inside the safe area (notch, home
    // indicator): the opening's titles while it plays, else play's HUD.
    // Even a clean inspection capture needs it: it is also the final
    // post-chain composite into the drawable.
    void draw (render::Renderer& r,
               const HudWorld& w,
               const OpeningDirector& opening,
               const FrameView& frame);

    // Upload the complete base map and prepare its vector overlays.
    void install_map (render::Renderer& r,
                      const GeneratedWorld& world,
                      const WorldLayout& sites,
                      std::span<const std::string> names,
                      std::span<const std::string> route_names,
                      ReliefMap sheet);

    // Retire the local map painter before releasing its source world.
    void forget_map ();

    // Unfold the relevant approaches, or the whole booked road aboard.
    bool market_map (const HudWorld& w);

    // Walker first. Valid until the next call or a change to the map
    // (the waypoint name, for example, belongs to the current pin).
    std::span<const MapSheet::Mark>
    map_marks (const HudWorld& w, std::span<const WildfireCluster> fires) &;

    Hud hud;
    // The main prompt, or the action under a pointer in display points.
    std::optional<Hud::PromptHit> prompt_hit (
      std::optional<std::pair<points_t, points_t>> pointer = {}) const;
    bool on_chart (points_t x, points_t y) const;
    DownhillClock downhill;
    MapSheet map;
    Navigator navigator;
    // Last absolute pointer in the atlas, for the terrain readout.
    std::optional<std::pair<points_t, points_t>> map_pointer;
    bool map_dragging = false;
    std::optional<Navigator::Pick> map_press;
    points_t map_drag_travel = 0.0f * u::pt;
    ActionWheel wheel;
    std::optional<HudBox> adventure_button;
    bool using_gamepad = false;
    Machine last_machine = Machine::bike;
    std::optional<position_t> skating_lake;
    std::optional<WorldGround::SkiRun> ski_run;
    // J in play opens the multiplayer menu (Hud::draw_multiplayer_menu).
    bool multiplayer_open = false;
    bool multiplayer_from_menu = false;
    Hud::MultiplayerView::Selection multiplayer_selection;
    bool multiplayer_editing = false;
    std::string multiplayer_input;
    Hud::MultiplayerView multiplayer_view (const HudWorld& w) const;
    // The lists the HUD is drawn into, the loading and game-over screens
    // too.
    render::DrawList dl;
    render::TextList text;
    render::CurveList curves;

  private:
#ifdef __EMSCRIPTEN__
    std::optional<RegionalRelief> m_local_paint;
#else
    std::future<MapSheet::LocalPicture> m_local_paint;
    plan_position_t m_paint_center = plan_position (0.0f, 0.0f);
    meters_t m_paint_span = 0.0f * u::m;
#endif
    // The survey stays put as the cursor, search, pins and routes move.
    // Retain one projection in local points, before safe-area translation.
    struct AtlasInk {
      std::optional<MapViewTransform> camera;
      std::optional<std::uint64_t> refinement;
      render::CurveList curves;
      std::vector<ContourLabel> labels;
      MapContourCache contours;
    } m_atlas_ink;
    MapCurveBounds m_curve_bounds;
    MapPen m_pen;
    // The survey and the bus stops borrow the installed world's names.
    // Rebuild only the moving part of the legend at each reading.
    struct Legend {
      std::vector<MapSheet::Mark> places, stops, marks;
      std::vector<std::string> tunnel_names;
      void survey (const GeneratedWorld& world,
                   const WorldLayout& sites,
                   std::span<const std::string> names,
                   std::span<const std::string> routes);
    } m_legend;
    MapStructures m_map_structures;

    static HudState hud_state_for (const FrameHud& reading);

    // The basket's tally, and the last thing reached for.
    void add_basket_readings (HudState& state, const HudWorld& w);

    // The meal just eaten, and what Space and the mount key do here.
    void add_camp_readings (HudState& state, const HudWorld& w);

    // The creel's tally and the last fish.
    void add_fishing_readings (HudState& state, const HudWorld& w);

    // What can be done here (affordances.hh): the prompt for what most
    // wants doing, and what the fire and hammock keys would do besides.
    void add_prompt (HudState& state, const HudWorld& w);

    // One waymark: where `at` falls in the frame, or which way it lies.
    // Nothing is marked nearer than `near`, and it fades in to `far`.
    static void add_waymark (HudState& state,
                             const FrameView& frame,
                             points_t width,
                             points_t height,
                             const char* name,
                             std::uint64_t who,
                             const position_t& at,
                             meters_t near,
                             meters_t far,
                             const DisplayColor& tint,
                             meters_t vanish = 0.0f * u::m);

    // How near a named place must be for a waymark to point to it.
    static constexpr meters_t place_waymark = 1200.0f * u::m;

    // The other players, nearby machines, a place, the closest fire
    // in range and any target selected at the radar terminal.
    void add_waymarks (HudState& state,
                       const HudWorld& w,
                       const FrameView& frame,
                       points_t width,
                       points_t height,
                       std::span<const WildfireCluster> fires);

    // The board over the bus stop nearest the subject, while it is near:
    // the stop's name and when the bus comes, over the sign, in the HUD
    // so that it is drawn after the scene's temporal resolve, which
    // would lay the last string's history over a new one.
    void add_bus_board (HudState& state,
                        const HudWorld& w,
                        const FrameView& frame,
                        points_t width,
                        points_t height);

    // The chart in the HUD's corner: the map sheet round the subject,
    // turned to the way the camera looks, with the marks on it.
    void add_chart (HudState& state,
                    const FrameView& frame,
                    std::span<const MapSheet::Mark> marks) const;

    // Keeps a crisp local regional relief texture centered near `subject` on
    // large worlds (> 15 km) so the minimap and zoomed map stay sharp.
    void update_local_map (render::Renderer& r,
                           const HudWorld& w,
                           plan_position_t subject);

    void draw_trail_map (const HudWorld& w,
                         render::DrawList& dl,
                         points_t width,
                         points_t height,
                         const position_t& subject,
                         direction_t heading) const;

    // The map over the view (M): the sheet is painted with the world (or
    // the first time it is unfolded), and what moves is marked on it each
    // frame. It takes the place of the rest of the HUD while it is open.
    void draw_map (render::Renderer& r,
                   const HudWorld& w,
                   std::span<const MapSheet::Mark> marks,
                   int width_pts,
                   int height_pts);

    // What the waymarks and prompts remember from frame to frame.
    VehicleWaymarks m_vehicle_waymarks;
    HudPrompts m_prompts;
  };
}

#endif
