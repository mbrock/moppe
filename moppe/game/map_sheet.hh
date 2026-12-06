#ifndef MOPPE_GAME_MAP_SHEET_HH
#define MOPPE_GAME_MAP_SHEET_HH

#include <moppe/color.hh>
#include <moppe/game/place_kind.hh>
#include <moppe/game/relief_map.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>
#include <moppe/render/texture_mips.hh>
#include <moppe/terrain/torus.hh>

#include <optional>
#include <span>
#include <string>
#include <utility>

namespace moppe::render {
  class Renderer;
}

namespace moppe::game {
  // The map unfolded over the view: the painted sheet (relief_map.hh) on
  // paper with a neatline, kilometre figures, a scale, and what moves on it
  // -- the walker, the vehicles, the camp, the buses and their stops. The first
  // press shows the whole world, the next a stretch round the walker, the third
  // folds it away.
  class MapSheet {
  public:
    enum class View { Closed, Whole, Near };

    // Something to find on the sheet. The first is the walker, whom the
    // near view keeps in the middle.
    struct Mark {
      enum class Kind {
        Walker,
        Companion,
        Bike,
        Jeep,
        Camp,
        // The road network's places (roads.hh): the trailhead, and the
        // rest drawn with their names.
        Place,
        // A bus on the loop, and a stop of its (bus.hh), whose name is
        // set only in the near view.
        Bus,
        BusStop,
      };
      Kind kind = Kind::Walker;
      terrain::torus_position_t position = terrain::torus_position (Vec3 ());
      // The way it faces, for those drawn as arrows.
      direction_t heading = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
      DisplayColor colour { 0.1f, 0.1f, 0.1f };
      const char* name = "";
      // Which place, for a Place.
      terrain::RoadPlace::Kind place = terrain::RoadPlace::Kind::Trailhead;
      // True when an idle parked machine sits inside the trailhead fleet depot;
      // collapsed on Whole view and shown cleanly without a text stack in Near.
      bool at_depot = false;

      // A place on the map rather than a thing, named in the sheet's
      // own lettering.
      bool named () const {
        return kind == Kind::Place && place_kind (place).named;
      }
    };

    View view () const noexcept {
      return m_view;
    }

    bool open () const noexcept {
      return m_view != View::Closed;
    }

    void show (View view) noexcept {
      m_view = view;
    }

    void turn () noexcept {
      m_view = m_view == View::Closed  ? View::Whole
               : m_view == View::Whole ? View::Near
                                       : View::Closed;
    }

    bool painted () const noexcept {
      return static_cast<bool> (m_texture);
    }

    // The uploaded picture and the ground it covers, for the chart in the
    // HUD's corner (hud.hh).
    const render::Texture* picture () const noexcept {
      return m_texture.get ();
    }

    plan_extent_t period () const noexcept {
      return m_sheet.period;
    }

    terrain::ElevationChange highest_above_sea () const noexcept {
      return m_sheet.highest_above_sea;
    }

    // Crisp local high-resolution sheet around the subject for large worlds.
    const render::Texture* local_picture () const noexcept {
      return m_local_texture.get ();
    }

    plan_position_t local_center () const noexcept {
      return m_local_center;
    }

    meters_t local_span () const noexcept {
      return m_local_span;
    }

    // Takes a painted sheet and uploads its picture.
    void set (render::Renderer& renderer, ReliefMap sheet);

    struct LocalPicture {
      ReliefMap sheet;
      render::RgbaMipChain mips;
    };

    // Uploads a crisp local regional sheet centered at `center` covering
    // `span`.
    void set_local (render::Renderer& renderer,
                    LocalPicture picture,
                    plan_position_t center,
                    meters_t span);

    // Stores sheet metadata without uploading a GPU texture (for headless
    // tests of coordinate picking).
    void set_metadata (ReliefMap sheet) {
      m_sheet = std::move (sheet);
    }

    // The world changed: the sheet is of another country.
    void forget ();

    // Maps a screen position (HUD points, y down, relative to the safe area)
    // inside the unfolded map's neatline to the nearest world plan position to
    // `reference`. Returns std::nullopt when closed or outside the neatline.
    std::optional<plan_position_t> pick (points_t x,
                                         points_t y,
                                         points_t width,
                                         points_t height,
                                         const position_t& reference) const;

    // Optional mouse hover target drawn on the unfolded sheet: screen position
    // in HUD points and a short elevation/water label beside the crosshair.
    struct Hover {
      points_t x {};
      points_t y {};
      std::string note;
    };

    void draw (render::DrawList& shapes,
               render::TextList& text,
               const render::Font* font,
               std::span<const Mark> marks,
               const std::string& title,
               points_t width,
               points_t height,
               const std::optional<Hover>& hover = std::nullopt) const;

  private:
    View m_view = View::Closed;
    ReliefMap m_sheet;
    render::TexturePtr m_texture;
    render::TexturePtr m_local_texture;
    plan_position_t m_local_center = plan_position (0.0f, 0.0f);
    meters_t m_local_span = 0.0f * u::m;
  };
}

#endif
