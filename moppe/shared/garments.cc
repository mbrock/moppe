#include <moppe/shared/garments.hh>

#include <moppe/environment.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/figure.hh>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace moppe::game::figure {
  namespace {
    thread_local const ScopedWeather* weather = nullptr;
    thread_local const ScopedSeat* seat = nullptr;
    thread_local const ScopedGarments* garments = nullptr;

    void draw_blossom (render::DrawList& dl, const AvatarSkeleton& k) {
      // A pink apple blossom on the cream cap above the left temple.
      const auto right = unit_direction (normalized (
        cross (direction_value (k.head_up), direction_value (k.head_forward))));
      dl.push ();
      dl.translate (k.neck);
      dl.translate (along (k.head_up, .232f * u::m) +
                    along (k.head_forward, .114f * u::m) -
                    along (right, .067f * u::m));
      dl.lit (true);
      dl.color (1.f, .54f, .71f);
      for (int i = 0; i < 5; ++i) {
        const auto angle = (2.f * PI * i / 5.f) * u::rad;
        dl.push ();
        dl.translate (along (right, .021f * libm::cos (angle) * u::m) +
                      along (k.head_up, .021f * libm::sin (angle) * u::m));
        dl.sphere (.014f * u::m, 10, 6);
        dl.pop ();
      }
      dl.color (1.f, .77f, .16f);
      dl.translate (along (k.head_forward, .009f * u::m));
      dl.sphere (.014f * u::m, 10, 6);
      dl.pop ();
    }

    void draw_santa_beard (render::DrawList& dl, const AvatarSkeleton& k) {
      dl.push ();
      dl.translate (k.neck);
      dl.lit (true);
      dl.set_texture (nullptr);
      dl.color (1.f, .968f, .89f);
      const auto right = unit_direction (normalized (
        cross (direction_value (k.head_up), direction_value (k.head_forward))));
      // Overlapping curls taper from both cheeks to below the chin.
      for (int row = 0; row <= 3; ++row) {
        const int span = 3 - row;
        for (int i = -span; i <= span; ++i) {
          dl.push ();
          dl.translate (
            along (right, .023f * i * u::m) +
            along (k.head_up,
                   (.047f + .012f * std::abs (i) - .032f * row) * u::m) +
            along (k.head_forward,
                   (.109f - .006f * i * i + .01f * row) * u::m));
          dl.sphere ((.033f + .003f * (row % 2)) * u::m, 12, 8);
          dl.pop ();
        }
      }
      dl.pop ();
    }

    DisplayColor dye (Cloak cloak) {
      switch (cloak) {
      case Cloak::Rust:
        return { .78f, .22f, .092f };
      case Cloak::Saffron:
        return { .96f, .58f, .095f };
      default:
        return { .13f, .38f, .29f };
      }
    }

    // Exact solution over an interval with constant uptake and loss.
    // dx/dt = gain (1 - x) - loss x. Rates are in play seconds.
    blend_weight_t exchange (blend_weight_t x,
                             seconds_t dt,
                             per_second_t gain,
                             per_second_t loss) {
      const auto rate = gain + loss;
      const auto target = scalar_value (gain / rate) * blend_weight[one];
      return target + (x - target) * std::exp (-scalar_value (rate * dt));
    }
  }

  Exposure exposure_at (seconds_t time,
                        scale_factor_t rain,
                        proportion_t sun,
                        proportion_t clouds,
                        direction_t wind) {
    const auto breeze = (1.7f + 4.8f * rain.numerical_value_in (one) +
                         .55f * std::sin (seconds_value (time) * 1.12f)) *
                        u::m / u::s;
    return { .rain = rain,
             .sun = sun * (1.f - .84f * clouds.numerical_value_in (one)),
             .wind = velocity (direction_value (wind) * speed_value (breeze)) };
  }

  void
  Fabric::step (seconds_t dt, Exposure sky, velocity_t motion, bool swimming) {
    if (swimming) {
      saturation = 1.f * blend_weight[one];
      surface_water = 1.f * blend_weight[one];
      warmth = {};
      return;
    }
    if (dt <= seconds_t {})
      return;
    // A lumped cloth water and heat reservoir. Airflow is relative to
    // the wearer. Solar gain heats the fabric, evaporation cools it.
    const auto wet = saturation.numerical_value_in (one);
    const auto rain = std::clamp (sky.rain.numerical_value_in (one), 0.f, 1.f);
    const auto sun = std::clamp (sky.sun.numerical_value_in (one), 0.f, 1.f);
    const auto speed =
      length (velocity_value (sky.wind - motion)) * u::m / u::s;
    const auto flow =
      std::sqrt (std::min (4.f, scalar_value (speed / (4.f * u::m / u::s))));
    const auto heat = warmth;
    const auto fire = sky.hearth.numerical_value_in (one);
    warmth = exchange (warmth,
                       dt,
                       (sun * .18f + fire * .35f) / u::s,
                       (.053f + .070f * wet + .042f * flow) / u::s);
    const auto mean_heat = ((heat + warmth) * .5f).numerical_value_in (one);
    const auto vapour =
      std::clamp (sky.vapour.numerical_value_in (one), 0.f, 1.f);
    const auto mist = vapour * (1.f - .68f * mean_heat);
    const auto evaporation = (.006f + .013f * flow + .044f * mean_heat) *
                             (1.f - .92f * rain) * (1.f - .88f * vapour) / u::s;
    saturation = exchange (
      saturation, dt, (rain * .115f + mist * .065f) / u::s, evaporation);
    // Rain beads up on the surface before soaking through. After a
    // swim gravity sheds most drops in a few seconds. Speed, sun and
    // a nearby fire shorten that interval further.
    const auto runoff =
      (.26f + .11f * flow + .12f * mean_heat + .19f * fire) / u::s;
    surface_water =
      exchange (surface_water,
                dt,
                (rain * (.96f + .68f * rain) + .24f * mist) / u::s,
                runoff);
  }

  ScopedWeather::ScopedWeather (Wardrobe& owners,
                                Exposure sky,
                                bool preview,
                                const Fabric* local)
      : wardrobe (owners), sky (sky), preview (preview), local (local),
        m_previous (weather) {
    ++wardrobe.frame;
    weather = this;
  }

  ScopedWeather::~ScopedWeather () {
    weather = m_previous;
  }

  ScopedSeat::ScopedSeat (std::span<const ClothCollider> obstacles,
                          bool riding) noexcept
      : obstacles (obstacles), riding (riding), m_previous (seat) {
    seat = this;
  }

  ScopedSeat::~ScopedSeat () {
    seat = m_previous;
  }

  ScopedGarments::ScopedGarments (std::uint32_t slot,
                                  seconds_t time,
                                  std::optional<position_t> at,
                                  bool swimming,
                                  bool indoors,
                                  bool seated)
      : slot (slot), swimming (swimming), indoors (indoors), seated (seated),
        m_previous (garments) {
    if (weather) {
      const bool mirror = slot == 0 && weather->preview;
      auto& actors = weather->wardrobe.actors;
      auto& outfit = mirror ? weather->wardrobe.mirror : actors[slot];
      state = &outfit;
      if (time < outfit.time)
        outfit = {};
      const auto dt = time - outfit.time;
      velocity_t motion {};
      if (at && outfit.previous && dt > seconds_t {} &&
          (*at - *outfit.previous).magnitude () < dt * (80.f * u::m / u::s))
        motion =
          velocity ((position_value (*at) - position_value (*outfit.previous)) /
                    seconds_value (dt));
      const auto sky = indoors || mirror ? Exposure {} : weather->sky;
      wind = sky.wind;
      // Local exposure lives on the simulation clock, even across a
      // checkpoint or an entire swim that was never drawn.
      if (slot == 0 && !mirror && weather->local)
        outfit.fabric = *weather->local;
      else if ((outfit.started && dt > seconds_t {}) || swimming)
        outfit.fabric.step (dt, sky, motion, swimming);
      outfit.started = true;
      outfit.previous = at;
      outfit.time = time;
    }
    garments = this;
  }

  ScopedGarments::~ScopedGarments () {
    garments = m_previous;
  }

  std::uint32_t ScopedGarments::owner () {
    return garments ? garments->slot : 0;
  }

  const Cloth* fit_garments (AvatarSkeleton& k,
                             const AvatarCustomization& style,
                             position_t origin,
                             std::uint64_t id) {
    if (!garments || !garments->state)
      return nullptr;
    auto& outfit = *garments->state;
    auto& motion = outfit.bodies[id];
    auto& cloth = motion.cloth;
    const bool stowed =
      seat ? !seat->riding && seat->obstacles.empty () : garments->indoors;
    const bool cloak = style.cloak != Cloak::None && !stowed;
    k.wetness = outfit.fabric.saturation;
    k.surface_water = outfit.fabric.surface_water;
    if (!garments->indoors && !garments->swimming && !k.full_face_helmet &&
        !(garments->slot == 0 && weather->preview)) {
      const auto headwind = -dot (velocity_value (garments->wind),
                                  direction_value (k.head_forward));
      const auto rain = weather->sky.rain.numerical_value_in (one);
      const auto veil = style.eyewear == Eyewear::None ? 1.f : .35f;
      const auto squint =
        veil *
        std::min (.65f, .36f * rain + .32f * smoothstep (2.f, 11.f, headwind)) *
        blend_weight[one];
      k.eyes_closed = std::max (k.eyes_closed, squint);
      k.focus = std::max (k.focus, 1.4f * squint);
    }
    // More than one cascade can request this same body. In the colour
    // pass reuse the exact same solve, even if the camera origin differs.
    const bool fresh =
      motion.frame != weather->wardrobe.frame || motion.time != outfit.time;
    if (fresh) {
      motion.frame = weather->wardrobe.frame;
      motion.time = outfit.time;
      cloth.step (
        k,
        { .time = outfit.time,
          // The swimmer moves through still water, sheltered from air flow.
          .wind = garments->swimming ? velocity_t {} : garments->wind,
          .wetness = k.wetness,
          .cloak = cloak,
          .backpack = k.wearing_pack,
          .seated = seat ? seat->riding : garments->seated,
          .origin = origin,
          .obstacles =
            seat ? seat->obstacles : std::span<const ClothCollider> {},
          .submerged = garments->swimming,
          .riding = seat && seat->riding,
          .yule = style.hairstyle == HairStyle::Yule });
    }
    k.hair_trail = cloth.hair ();
    k.pompom_sway = cloth.pompom ();
    k.hem_sway = cloth.hem ();
    for (int i = 0; i < 2; ++i)
      k.sleeve_sway[i] = cloth.cuff (i);
    // Per-frame measurements for paired takes. Express the hem relative
    // to the body so that a turn does not look like a wind impulse.
    static const bool trace = environment ("MOPPE_CLOTH_REPORT");
    if (trace && fresh) {
      const auto hem =
        cloak ? cloth.point (Cloth::rows - 1, Cloth::columns / 2) : k.pelvis;
      const auto d = position_value (hem) - position_value (k.pelvis);
      const auto tail = displacement_value (k.hair_trail);
      const auto root = position_value (k.pelvis);
      const auto offset = position_value (origin);
      std::fprintf (stderr,
                    "fabric %.4f %llu rain %.3f wet %.4f heat %.4f "
                    "hem %.4f %.4f %.4f hair %.4f %.4f %.4f "
                    "origin %.4f %.4f %.4f pelvis %.4f %.4f %.4f\n",
                    seconds_value (outfit.time),
                    static_cast<unsigned long long> (id),
                    weather->sky.rain.numerical_value_in (one),
                    k.wetness.numerical_value_in (one),
                    outfit.fabric.warmth.numerical_value_in (one),
                    dot (d, direction_value (k.right)),
                    d[1],
                    dot (d, direction_value (k.forward)),
                    tail[0],
                    tail[1],
                    tail[2],
                    offset[0],
                    offset[1],
                    offset[2],
                    root[0],
                    root[1],
                    root[2]);
    }
    return cloak ? &cloth : nullptr;
  }

  const Cloth* apply_garments (render::DrawList& dl,
                               AvatarSkeleton& k,
                               const AvatarCustomization& style,
                               std::uint64_t id,
                               bool headless,
                               const render::Texture* atlas) {
    if (!garments)
      return nullptr;
    const auto origin =
      position (position_value (dl.origin ()) +
                dl.matrix ().transform_point (Vec3 (0, 0, 0)));
    const auto* cloak = fit_garments (k, style, origin, id);
    if (cloak && !headless)
      cloak->draw (dl, dye (style.cloak), atlas, &k);
    // Match the swatches so peers see the pin without a new wire field.
    if (!headless && !k.full_face_helmet && style.hairstyle == HairStyle::Cap &&
        style.cap == 6 && style.jacket == 1)
      draw_blossom (dl, k);
    if (!headless && !k.full_face_helmet && style.kind == AvatarKind::Santa)
      draw_santa_beard (dl, k);
    if (!headless && style.hairstyle == HairStyle::Yule)
      draw_yule_hat (
        dl, k, style.kind == AvatarKind::Elf, style.paint_for ("skin", {}));
    return cloak;
  }
}
