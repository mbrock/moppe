#include <moppe/game/graphics_settings.hh>

namespace moppe::game {
  GraphicsSettings default_graphics_settings () {
    GraphicsSettings settings = high_graphics_settings ();
    settings.render_scale_override = 0.5f * scale_factor[one];
    return settings;
  }

  GraphicsSettings deck_graphics_settings () {
    GraphicsSettings settings;
    settings.target_frame_rate = 30.f * u::Hz;
    settings.minimum_scene_share = 0.6875f * proportion[one];
    // Keep the near trees and meadow, but hand off to boughs and sward
    // sooner. Sample the resulting silhouettes at the real scene size.
    settings.vegetation_detail = 0.55f * scale_factor[one];
    settings.motion_blur = false;
    settings.depth_of_field = false;
    return settings;
  }

  GraphicsSettings high_graphics_settings () {
    GraphicsSettings settings;
    settings.contact_view = render::ContactView::material;
    settings.rock_view = render::RockView::pbr;
    return settings;
  }

  GraphicsSettings balanced_graphics_settings () {
    GraphicsSettings settings;
    settings.scene_scale = 2.0f / 3.0f * scale_factor[one];
    return settings;
  }

  GraphicsSettings low_graphics_settings () {
    GraphicsSettings settings;
    settings.scene_scale = 0.5f * scale_factor[one];
    settings.terrain_shadows = false;
    // Keep ocean enabled. It also draws inland water and the ice we ride on.
    settings.vehicle_effects = false;
    settings.star_effects = false;
    settings.depth_of_field = false;
    settings.motion_blur = false;
    settings.bloom = false;
    settings.auto_exposure = false;
    settings.lens_flare = false;
    settings.undergrowth = false;
    return settings;
  }

  GraphicsSettings apple_tv_graphics_settings () {
    GraphicsSettings settings;
    // A15 has to feed a 4K television as well as reconstruct the scene. Keep
    // the water and moment-to-moment effects, but avoid the passes whose cost
    // scales across the whole image or explodes into dense procedural
    // geometry. The temporal resolve restores the output footprint from this
    // 540p scene.
    settings.scene_scale = 0.5f * scale_factor[one];
    settings.terrain_shadows = false;
    settings.depth_of_field = false;
    settings.motion_blur = false;
    settings.bloom = false;
    settings.auto_exposure = false;
    settings.undergrowth = false;
    return settings;
  }
}
