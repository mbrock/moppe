#ifndef MOPPE_GAME_GRAPHICS_SETTINGS_HH
#define MOPPE_GAME_GRAPHICS_SETTINGS_HH

#include <moppe/gfx/math.hh>
#include <moppe/render/ground_contact.hh>
#include <moppe/render/types.hh>

#include <array>
#include <string_view>

namespace moppe::game {
  // Launch switches and saved camera reports use the same spelling.
  // Indexed by the shader selectors in ground_contact.hh.
  inline constexpr std::array<std::string_view, 3> contact_names { "off",
                                                                   "soil",
                                                                   "field" };
  inline constexpr std::array<std::string_view, 5> rock_names {
    "off", "pbr", "relief", "field", "flat"
  };

  struct GraphicsSettings {
    scale_factor_t scene_scale = 1.0f * scale_factor[one];
    // Zero uses scene_scale relative to the point-resolution baseline.
    // A positive value is an absolute fraction of drawable resolution.
    scale_factor_t render_scale_override = 0.0f * scale_factor[one];
    // The most scene pixels the 3D passes may cover at scene_scale 1, in
    // megapixels.  Point resolution alone does not bound the scene on a
    // desktop display attached at 1x, so this is what keeps an oversized
    // drawable costing resolution rather than frame rate.  Zero disables
    // the budget and restores the point-relative rule on its own.
    float scene_megapixel_budget = 4.2f;
    // The frame rate play targets by shedding scene resolution. Zero
    // never sheds any; so does an explicit render scale, which is a
    // promise about the scene's size.
    frequency_t target_frame_rate = 60.0f * u::Hz;
    // A lower bound relative to the ordinary scene dimensions. Zero
    // leaves the renderer's default floor in place.
    proportion_t minimum_scene_share = 0.f * proportion[one];
    scale_factor_t vegetation_detail = 1.f * scale_factor[one];
    // Late afternoon: a lower, warmer sun with longer shadows (a half is
    // the horizon; shared/daylight.hh).
    proportion_t sun_height = 0.62f * proportion[one];

    bool terrain_shadows = true;
    bool ocean = true;
    bool vehicle_effects = true;
    bool star_effects = true;
    bool depth_of_field = true;
    bool motion_blur = true;
    bool bloom = true;
    bool auto_exposure = true;
    bool lens_flare = true;
    render::RockView rock_view = render::RockView::off;
    render::ContactView contact_view = render::ContactView::off;
    bool undergrowth = true;
  };

  // Ordinary play favors stable high-refresh presentation. Explicit quality
  // presets remain available as named alternatives.
  GraphicsSettings default_graphics_settings ();
  GraphicsSettings deck_graphics_settings ();
  GraphicsSettings high_graphics_settings ();
  GraphicsSettings balanced_graphics_settings ();
  GraphicsSettings low_graphics_settings ();
  // Apple TV renders the scene below UIKit point resolution and leaves dense
  // procedural ground cover and full-frame cinematic passes to the high
  // preset. Water, particles, vehicle effects, and temporal reconstruction
  // remain enabled by default.
  GraphicsSettings apple_tv_graphics_settings ();
}

#endif
