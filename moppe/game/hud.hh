#ifndef MOPPE_GAME_HUD_HH
#define MOPPE_GAME_HUD_HH

#include <moppe/color.hh>
#include <moppe/game/action_wheel.hh>
#include <moppe/game/affordances.hh>
#include <moppe/game/companion.hh>
#include <moppe/game/doing.hh>
#include <moppe/game/field_guide.hh>
#include <moppe/game/map_vectors.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/place_kind.hh>
#include <moppe/game/rescue.hh>
#include <moppe/gfx/math.hh>
#include <moppe/platform/input.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/screen.hh>
#include <moppe/render/text.hh>
#include <moppe/shared/game_clock.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace moppe {
  namespace render {
    class Renderer;
  }

  namespace game {
    // Game state consumed by the overlay.  Hud::draw clamps normalized
    // inputs before deriving geometry.
    // What the HUD's readings remember from frame to frame: whose Space
    // was last prompted (HudState::thumb_hint), since when, and whether
    // the bike's and the boat's boosts and the wheelie have been tried;
    // and the last catch's note, which the state points into.
    struct HudPrompts {
      std::optional<Doing> thumb_mode;
      play_time_t thumb_from = play_time (0.0);
      bool boost_tried[2] = { false, false };
      bool wheelie_tried = false;
      std::string catch_note;
      // The words of the prompt (HudState::prompt_keyed) and any secondary
      // touch button offers (HudState::button_offers).
      std::string keyed;
      std::string unkeyed;
      std::array<std::string, 8> offer_labels {};
    };

    // A box on the screen: left, top, right, bottom.
    using HudBox = render::ScreenBounds;

    struct HudState {
      // length(bike().velocity()) * 3.6f, in km/h; ignored while on_foot.
      kilometres_per_hour_t speed = 0.0f * (u::km / u::h);
      // bike().boost_charge(): 0..1.  The gauge's reserve dashes.
      proportion_t boost_ready = 1.0f * proportion[one];
      // The remaining readings feed only the diagnostic overlay.
      proportion_t health = 1.0f * proportion[one];
      meters_t odometer = 0.0f * u::m;
      int lives = 10;
      int stars = 0;
      int score = 0;
      seconds_t airtime = 0.0f * u::s;
      degrees_t spin = 0.0f * u::deg;
      seconds_t landed_airtime = 0.0f * u::s;
      degrees_t landed_spin = 0.0f * u::deg;
      int landed_points = 0;
      bool landed_clean = false;
      seconds_t landed_age = 10.0f * u::s;
      // The wheelie under way on the back wheel (0 when there is none),
      // the last one's length and points, the longest, and the time
      // since the last one ended.
      meters_t wheelie = 0.0f * u::m;
      meters_t last_wheelie = 0.0f * u::m;
      int last_wheelie_points = 0;
      meters_t best_wheelie = 0.0f * u::m;
      seconds_t wheelie_age = 10.0f * u::s;
      // Riding the motocross, which wheelies; and whether to prompt for
      // it, as the jets are prompted (thumb_hint).
      bool wheelies = false;
      bool wheelie_hint = false;
      bool on_foot = false;
      // Soaring turns the gauge into an airspeed instrument with a climb
      // readout.
      bool gliding = false;
      // What most wants doing here (game/affordances.hh): the button that
      // does it, if it shows one, and the words with a key for it
      // ("Drive the tractor") and without ("Tractor within reach").
      std::optional<Button> prompt_key;
      std::optional<Affordance> prompt_act;
      std::optional<Affordance> shore_cast;
      proportion_t strike_left {};
      const CableCar* cable = nullptr;
      bool sauna_use = false;
      const char* prompt_keyed = nullptr;
      const char* prompt_unkeyed = nullptr;
      // Flying it: whether it is low and slow enough to step out.
      bool flying = false;
      bool swimming = false;
      bool submerged = false;
      bool can_step_out = false;
      // Riding a bike, whose rear brake Shift stamps on.
      bool skids = false;
      speed_t vertical_speed = 0.0f * (u::m / u::s);
      // Real draw-callback interval: paces the fades and feeds the
      // diagnostic frame rate.
      seconds_t frame_time = (1.0f / 60.0f) * u::s;
      // Zero is world +Z (north), positive turns east.
      heading_t heading = 0.0f * moppe::heading[si::radian];
      // Edible mushrooms, eggs and fruit. Fish are counted separately.
      int basket_total = 0;
      // The last mushroom reached for and how long ago; a refused one was
      // poisonous and stayed where it grew.
      const char* reached_name = nullptr;
      seconds_t reached_age = 100.0f * u::s;
      bool reached_refused = false;
      std::optional<MushroomKind> reached_kind;
      // How many fish are in the creel, and the last one landed or
      // lost, said for a moment afterwards.
      int fish_total = 0;
      std::optional<Fish> caught;
      proportion_t cooking {};
      doneness_t frying {};
      const char* catch_note = nullptr;
      seconds_t catch_age = 100.0f * u::s;
      // What a keyboard needs no prompt for, said for a host that offers
      // every action as a button (platform::offer_actions): what Space
      // does here, what F does from the saddle or the seat, and whether
      // the hammock beside the walker can come down and a fire be lit or
      // put out.
      const char* thumb = nullptr;
      const char* dismount = nullptr;
      // Whether the keyboard's prompt should say what Space does when it
      // has nothing else to say: riding the bike or the boat before its
      // boost has been tried.
      bool thumb_hint = false;
      bool can_take_down = false;
      bool can_light_fire = false;
      bool can_douse_fire = false;
      bool can_mount_pogo = false;
      bool winter_gear = false;
      bool adventure = false;
      bool using_gamepad = false;
      bool pad_pointer = false;
      // Additional button offers from active affordances (vehicle equipment,
      // water bucket, fire hose, etc.) exposed to touch hosts via
      // platform::offer_actions.
      struct ButtonOffer {
        Button button = Button::use;
        const char* label = nullptr;
        // A live action also gets a clickable key beside the prompt.
        std::optional<Affordance> action {};
      };
      std::array<ButtonOffer, 8> button_offers {};
      int button_offer_count = 0;
      // The ingredients of the last meal, in cooking order.
      bool ate_fish = false;
      bool ate_eggs = false;
      bool ate_mushrooms = false;
      bool burnt = false;
      seconds_t meal_age = 100.0f * u::s;
      proportion_t filtering {};
      // Lying in the hammock: the hour of the day, 0..24.
      bool resting = false;
      bool bench_clock = false;
      bool fast_clock = false;
      bool garden_seat = false;
      hours_t clock = 0.0f * u::h;
      // Something worth finding that is out of the way -- the other
      // player, the nearest named place, or a parked machine -- over it
      // when it is in view, and otherwise at the frame's edge pointing
      // the way. Marks whose words would meet on the screen are drawn as
      // one (group_waymarks).
      struct Waymark {
        // Who it is: one bit each, so that a group is a set of them that
        // stays the same from frame to frame.
        enum Who : std::uint64_t {
          Vehicles = (1ull << machine_count) - 1,
          CompanionBase = 1ull << machine_count,
          CompanionMask = ((1ull << max_companions) - 1u) << machine_count,
          Companion = CompanionBase,
          Place = 1ull << (machine_count + max_companions),
          Wildfire = 1ull << (machine_count + max_companions + 1),
          RadarTarget = 1ull << (machine_count + max_companions + 2),
        };
        // The bit a machine's mark is.
        static constexpr unsigned of (Machine machine) noexcept {
          return 1u << static_cast<unsigned> (machine);
        }
        // The bit the `slot`-th companion's mark is.
        static constexpr std::uint64_t companion (std::size_t slot) noexcept {
          return CompanionBase
                 << (slot < max_companions ? slot : max_companions - 1);
        }
        std::uint64_t who = 0;
        // The machine's silhouette, if it is one.
        unsigned vehicles () const noexcept {
          return static_cast<unsigned> (who & Vehicles);
        }
        // If this is a companion driving a machine, that machine's bit.
        unsigned riding = 0;
        const char* name = "";
        position_t position = moppe::position (Vec3 ());
        // Where the arrow goes, and which way it points: counterclockwise
        // from screen right.
        points_t x = 0.0f * u::pt, y = 0.0f * u::pt;
        radians_t angle = 0.0f * u::rad;
        bool in_view = false;
        // How far it is, and how far faded in.
        meters_t metres = 0.0f * u::m;
        opacity_t alpha = 0.0f * opacity[one];
        DisplayColor colour { 1.0f, 1.0f, 1.0f };
      };
      std::array<Waymark, 32> waymarks {};
      int waymark_count = 0;
      std::optional<HudBox> timetable;
      points_t caption_top {};
      bool scanning_vehicles = false;
      // The chart in the corner: the map sheet's picture (map_sheet.hh)
      // turned so that the way the camera looks is up, round the
      // subject, in a compass bezel whose letters keep to the world's
      // quarters. No picture, no chart.
      struct Chart {
        const render::Texture* picture = nullptr;
        // Optional crisp local sheet around `local_center` covering
        // `local_span`, preferred over the whole-world picture on large worlds.
        const render::Texture* local_picture = nullptr;
        plan_position_t local_center = plan_position (0.0f, 0.0f);
        meters_t local_span = 0.0f * u::m;
        // The picture's period on the ground, and the world's +X and +Z
        // run across and down it (north is -Z, at the top).
        plan_extent_t period = Vec2 (0.0f, 0.0f) * spatial_extent[si::metre];
        // Where the subject stands, and the way ahead on the ground (the
        // HUD makes it a unit vector).
        plan_position_t subject = plan_position (0.0f, 0.0f);
        plan_direction_t ahead = plan_unit_direction (Vec2 (0.0f, -1.0f));
        // The way the subject faces, which the mark at the middle points.
        plan_direction_t facing = plan_unit_direction (Vec2 (0.0f, -1.0f));
        // 0 in the dark of night, 1 by day: the paper dims with the light.
        proportion_t daylight = 1.0f * proportion[one];
        // What else is on it.
        struct Pin {
          enum class Kind {
            Companion,
            Bike,
            Machine,
            Camp,
            Sauna,
            Music,
            Garden,
            // The road network's places (game/place_kind.hh): named
            // ones are shown only while on the chart, not on its rim.
            Place,
            // A bus and a bus stop (bus.hh), only while on the chart.
            Bus,
            BusStop,
          };
          Kind kind = Kind::Machine;
          terrain::RoadPlace::Kind place = terrain::RoadPlace::Kind::Trailhead;
          terrain::torus_plan_position_t position =
            terrain::torus_plan_position (Vec2 (0.0f, 0.0f));
          DisplayColor colour { 0.1f, 0.1f, 0.1f };
          bool keep_bearing = false;
          opacity_t visibility (points_t distance, points_t rim) const;
        };
        std::array<Pin, 64> pins {};
        int pin_count = 0;
      };
      Chart chart {};
      // A word about the other player, when there is one, and how long
      // ago it was said.
      const char* notice = nullptr;
      seconds_t notice_age = 100.0f * u::s;
      // Suppress bottom-right clutter while the phone is open.
      bool phone_open = false;
    };

    // Keep a single silhouette where the player is looking. During
    // a scan keep the nearest few, including those outside the view.
    class VehicleWaymarks {
    public:
      // Returns the number of marks retained at the start of the span.
      int select (std::span<HudState::Waymark> vehicles,
                  points_t width,
                  points_t height,
                  bool scanning);

    private:
      std::uint64_t m_focus = 0;
    };

    // Which waymarks share one marker. Marks start alone and any two
    // groups of the same kind (in view, or at the edge) whose boxes --
    // what `box` says a group's marker covers -- come within a few points
    // of each other become one, until no two meet; so the markers drawn
    // never overlap, and a group opens out again once its members draw
    // apart on the screen. Groups that were together (`before`, as sets
    // of `who`) keep together until a wider gap opens, so that a group
    // does not flicker at the threshold. Faded-out marks join nothing.
    // Each group is a set of indices into `marks`, as bits.
    std::vector<unsigned>
    group_waymarks (std::span<const HudState::Waymark> marks,
                    const std::function<HudBox (unsigned)>& box,
                    std::span<const std::uint64_t> before);

    // The overlay keeps out of the way of the landscape.  In ordinary play
    // it is a single quiet speedometer -- a hairline arc with a riding
    // notch around a numeral -- and, only when they apply, short prompts
    // that fade in and out.  Everything is set in one TrueType face through
    // Slug, so text and the gauge's arcs are exact at any display scale.
    // The old instrument chrome (score, hearts, trick callouts, compass,
    // frame telemetry, trail map) survives as a diagnostic overlay behind
    // set_diagnostics (the H key, or MOPPE_HUD=debug).
    class Hud {
    public:
      void toggle_clock () {
        m_clock_pinned = !m_clock_pinned;
      }
      Hud ();
      // The exact display rectangle survives a fade. Its action does
      // not, so a late click cannot reach the ground or the next offer.
      struct PromptHit {
        HudBox box;
        std::optional<Affordance> action;
        bool sauna_use = false;
        bool bench_clock = false;
        bool basket = false;
        bool cable = false;
        bool contains (points_t x, points_t y) const {
          return box.contains (x, y);
        }
      };
      void reset_prompt_hit () {
        m_prompt_hit.reset ();
        m_secondary_hits.clear ();
      }
      std::optional<PromptHit> prompt_hit () const {
        return m_prompt_hit;
      }
      std::optional<PromptHit> prompt_hit (points_t x, points_t y) const {
        if (m_prompt_hit && m_prompt_hit->contains (x, y))
          return m_prompt_hit;
        for (const auto& hit : m_secondary_hits)
          if (hit.contains (x, y))
            return hit;
        return {};
      }

      // Out of line, where Shape is complete.
      ~Hud ();

      // Loads the face and the gauge shapes; call once after the renderer
      // is up.  A missing font leaves the overlay blank rather than
      // stopping the game.
      void load (render::Renderer& renderer);
      void align_to (render::DisplayScale density) {
        if (m_font)
          m_font->align_to (density);
      }

      void draw (render::DrawList& dl,
                 render::TextList& text,
                 const HudState& state,
                 points_t width,
                 points_t height);

      // Bounds shared by waymarks, scanner labels and keyed prompts.
      HudBox chart_bounds (points_t width, points_t height) const;
      void reserve_chart (std::optional<HudBox> chart) {
        m_navigator = chart;
        if (chart)
          m_last_chart_view.reset ();
      }

      // View transform of the corner minimap drawn in the most recent `draw`,
      // for layering analytic quadratic Bézier roads, rivers, and trails
      // inside its glass bezel.
      const std::optional<MapViewTransform>& last_chart_view () const noexcept {
        return m_last_chart_view;
      }

      // "Sorry.  You are in great pain."  Covers the frame in black.
      void draw_game_over (render::DrawList& dl,
                           render::TextList& text,
                           points_t width,
                           points_t height);

      static void postmark (render::CurveList& ink,
                            Letter letter,
                            points_t cx,
                            points_t cy,
                            points_t size,
                            opacity_t alpha,
                            bool paper);
      void draw_sheet (render::DrawList&,
                       render::TextList&,
                       render::CurveList&,
                       points_t,
                       points_t,
                       const ActionWheel&);
      ActionWheel::Hit sheet_hit (const ActionWheel&, points_t, points_t) const;
      void draw_action_wheel (render::DrawList& dl,
                              render::TextList& text,
                              points_t width,
                              points_t height,
                              const ActionWheel& wheel,
                              bool online = false) const;

      // What the multiplayer menu (J in play) shows: current world, transport
      // status, inline address/room field, any error or mismatch notice, and
      // the connected players with their jacket colours.
      struct MultiplayerView {
        struct PeerLine {
          DisplayColor jacket { 0.85f, 0.85f, 0.85f };
          std::string name;
          std::string activity;
          std::string distance;
          bool ride = false;
          int delay_ms = 0;
        };
        bool active = false;
        bool editing = false;
        bool pad = false;
        int chosen = 0;
        DisplayColor self_jacket { 0.22f, 0.45f, 0.78f };
        std::string self_name;
        std::string world_line;
        std::string status_line;
        std::string input;
        std::string error_line;
        std::vector<PeerLine> peers;
        bool on_foot = false;
        // Transport choices 0..3, then the roster in display order.
        static constexpr int connections = 4;
        struct Selection {
          // Follow the same friend through arrivals and departures.
          int connection = 0;
          std::uint64_t player = 0;
          int row (std::span<const CompanionSnapshot> friends) const;
          void select (std::span<const CompanionSnapshot> friends, int choice);
        };
        struct Layout {
          points_t x, y, unit;
          int friends;
          points_t row (int choice) const;
          int hit (points_t px, points_t py) const;
        };
        static constexpr points_t panel_height (int rows,
                                                points_t unit = 1.f * u::pt) {
          return (317.f + 32.f * std::max (1, rows)) * unit;
        }
        Layout layout (points_t width, points_t height) const;
      };

      void draw_multiplayer_menu (render::DrawList& dl,
                                  render::TextList& text,
                                  points_t width,
                                  points_t height,
                                  const MultiplayerView& view) const;

      // Notes that `key` (by its name; none offers nothing) does `action`
      // just now.
      void offer (const std::string& key, const std::string& action);
      HudBox draw_adventure_button (render::DrawList&,
                                    render::TextList&,
                                    points_t width,
                                    bool packing,
                                    bool toboggan = false) const;

      // A centred key-and-action prompt at the bottom of the frame, as
      // used in play; the cinematic reuses it for its ride prompt.
      std::optional<HudBox>
      draw_prompt (render::TextList& text,
                   const std::string& key,
                   const std::string& action,
                   opacity_t alpha,
                   points_t width,
                   points_t height,
                   std::optional<Machine> ride = {}) const;

      // Hands the host this frame's offers -- the prompts drawn since the
      // last call and what else there was to do -- and learns whether it
      // shows them itself. Call once a frame, after drawing.
      void publish_offers ();

      // The opening's prompt to skip ahead and begin; nothing on a
      // touch screen, which has no key for it.
      void draw_ride_prompt (render::TextList& text,
                             opacity_t alpha,
                             points_t width,
                             points_t height);

      // One line of the opening's titles: the game's name large at the
      // centre of the frame, or a small credit in its lower third, unless
      // `y` (a fraction of the frame's height) places it.
      void draw_title_card (render::TextList& text,
                            bool title,
                            const std::string& line,
                            opacity_t alpha,
                            proportion_t y,
                            points_t width,
                            points_t height) const;

      // A caption belongs to its world point. Its final type bounds also
      // describe where a pointer can choose it.
      struct Callout {
        points_t x, y, em, line_y;
        HudBox label;
        bool left;

        bool contains (points_t px, points_t py, bool named) const;
      };
      Callout callout (points_t x,
                       points_t y,
                       points_t width,
                       points_t height,
                       const std::string& title,
                       const std::string& detail,
                       bool focus,
                       points_t margin = {}) const;
      struct CalloutStyle {
        DisplayColor ink;
        opacity_t alpha;
        bool named = true;
        bool hovered = false;
        bool pin = true;
      };
      void draw_callout (render::CurveList& curves,
                         render::TextList& text,
                         const Callout& box,
                         const std::string& title,
                         const std::string& detail,
                         CalloutStyle style) const;

      // Text with a soft shade beneath it, so light lettering stays
      // legible over snow and sky alike.
      void
      draw_shaded (render::TextList& text,
                   points_t x,
                   points_t y,
                   const std::string& line,
                   const render::TextStyle& style,
                   render::TextAlign align = render::TextAlign::Left) const;

      bool hidden () const {
        return m_hidden;
      }

      bool diagnostics () const {
        return m_diagnostics;
      }

      void set_diagnostics (bool on) {
        m_diagnostics = on;
      }

      // The HUD face, for other overlays (loading screen); null until
      // load() succeeds.
      const render::Font* font () const {
        return m_font.get ();
      }

      const render::Texture* guide () const {
        return m_guide.get ();
      }
      void draw_picture (render::DrawList& dl,
                         int picture,
                         points_t x,
                         points_t y,
                         points_t size,
                         DisplayColor tint = { 1, 1, 1 },
                         opacity_t alpha = 1.f * opacity[one]) const;
      void draw_action (render::TextList& text,
                        WheelAction icon,
                        points_t x,
                        points_t y,
                        points_t size,
                        DisplayColor colour) const;

    private:
      void
      menu_label (render::TextList& text,
                  points_t x,
                  points_t y,
                  std::string_view words,
                  points_t size,
                  points_t limit,
                  DisplayColor colour,
                  magnitude_t tracking = {},
                  render::TextAlign align = render::TextAlign::Center) const;
      void draw_controls (render::TextList& text,
                          const ActionWheel& wheel,
                          const ActionWheel::GuideLayout& layout) const;
      struct Shape;

      void draw_gauge (render::TextList& text,
                       const HudState& state,
                       seconds_t dt,
                       points_t width,
                       points_t height);
      void draw_find (render::DrawList& dl,
                      render::TextList& text,
                      int plate,
                      std::string name,
                      const std::string& note,
                      bool warning,
                      opacity_t alpha,
                      HudBox room) const;
      void draw_basket (render::DrawList& dl,
                        render::TextList& text,
                        const HudState& state,
                        seconds_t dt,
                        points_t width,
                        points_t height);
      void draw_clock (render::TextList& text,
                       const HudState& state,
                       seconds_t dt,
                       points_t width,
                       points_t height);
      void draw_waymarks (render::TextList& text,
                          const HudState& state,
                          seconds_t dt,
                          points_t width,
                          points_t height);
      void draw_chart (render::DrawList& dl,
                       render::TextList& text,
                       const HudState& state,
                       seconds_t dt,
                       points_t width,
                       points_t height);
      void draw_prompts (render::DrawList& dl,
                         render::TextList& text,
                         const HudState& state,
                         seconds_t dt,
                         points_t width,
                         points_t height);
      void draw_diagnostics (render::DrawList& dl,
                             render::TextList& text,
                             const HudState& state,
                             points_t width,
                             points_t height);
      // A keycap with its action beside it, from x along the baseline, in
      // `words` (a prompt's, by default), and how wide that runs.
      render::TextStyle prompt_words (opacity_t alpha) const;
      points_t keyed_width (const std::string& key,
                            const std::string& action,
                            const render::TextStyle& words) const;
      void draw_keyed (render::TextList& text,
                       points_t x,
                       points_t baseline,
                       const std::string& key,
                       const std::string& action,
                       const render::TextStyle& words,
                       opacity_t alpha) const;
      void place_shape (render::TextList& text,
                        const render::SlugGlyph& shape,
                        points_t cx,
                        points_t cy,
                        points_t scale,
                        radians_t angle,
                        DisplayColor colour,
                        opacity_t alpha,
                        points_t softness = 1.0f * u::pt) const;

      std::unique_ptr<render::Font> m_font;
      render::TexturePtr m_guide;
      render::TexturePtr m_pictures;
      struct Notebook;
      // Keep NXT's layout types in the notebook translation unit.
      struct CloseNotebook {
        void operator() (Notebook*) const noexcept;
      };
      std::unique_ptr<Notebook, CloseNotebook> m_page;
      render::GlyphSetPtr m_shapes;
      std::unique_ptr<Shape> m_shape;

      bool m_diagnostics;
      // MOPPE_HUD=none: nothing over the picture, for films.
      bool m_hidden = false;
      frequency_t m_fps = 0.0f * u::Hz;
      // Smoothed visibility of each element; a prompt keeps its last words
      // while it fades out. The reserve lingers for m_reserve_hold.
      opacity_t m_gauge_alpha = 0.0f * opacity[one];
      opacity_t m_reserve_alpha = 0.0f * opacity[one];
      seconds_t m_reserve_hold = 0.0f * u::s;
      opacity_t m_prompt_alpha = 0.0f * opacity[one];
      opacity_t m_basket_alpha = 0.0f * opacity[one];
      bool m_clock_pinned = false;
      opacity_t m_clock_alpha = 0.0f * opacity[one];
      // The chart's visibility and the radius of ground it shows, which
      // widens with speed;
      opacity_t m_chart_alpha = 0.0f * opacity[one];
      meters_t m_chart_reach = 0.0f * u::m;
      std::optional<HudBox> m_navigator;
      std::optional<MapViewTransform> m_last_chart_view;
      // The waymarks' markers, each a set of HudState::Waymark::who and
      // how far it has faded in: those of this frame come up and those
      // no longer drawn fade away, so that a group opens out or closes
      // up by crossing over rather than in a jump.
      struct Marker {
        std::uint64_t who;
        opacity_t alpha;
        bool live; // grouped so in the last frame
      };
      std::vector<Marker> m_markers;
      std::optional<PromptHit> m_prompt_hit;
      std::vector<PromptHit> m_secondary_hits;
      std::string m_prompt_key;
      std::string m_prompt_action;
      // What this frame offers the player, and whether the host shows it.
      std::vector<platform::Offer> m_offers;
      bool m_host_offers = false;
    };
  }
}

#endif
