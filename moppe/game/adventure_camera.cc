#include <moppe/game/adventure_camera.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/runtime/decision.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  Outlook
  outlook (const WorldGround& ground, position_t feet, direction_t way) {
    // A road through trees has a long centre ray but little room on either
    // shoulder. Count both shoulders, and stop at the first enclosing ridge.
    constexpr auto reach = 22.f * u::m;
    const auto eye = displacement (meters_t {}, 1.7f * u::m, meters_t {});
    Outlook view;
    for (int i = -2; i <= 2; ++i) {
      const auto ray =
        unit_direction (yawed (direction_value (way), i * .54f * u::rad));
      const auto clear = ground.trunks.cast_mover (
        feet, eye, eye, .85f * u::m, along (ray, reach));
      auto room = band (.05f * proportion[one], .85f * proportion[one], clear);
      for (int step : { 6, 18, 45, 110, 260 }) {
        const auto d = float (step) * u::m;
        const auto at = plan (feet) + plan (along (ray, d));
        const auto land = ground.elevation (at);
        const auto water = ground.still_water (at);
        const auto height =
          terrain::surface_elevation_value (std::max (land, water)) * u::m;
        const auto rise = height - y_of (feet);
        if (rise > 2.f * u::m + .12f * d) {
          if (step <= 45)
            room *= .35f;
          break;
        }
        if (step <= 45) {
          const auto cover = ground.generated.reading<map::forest_cover> (
            at_height (at, height));
          room = std::min (room,
                           band (.65f * map::forest_cover[one],
                                 .1f * map::forest_cover[one],
                                 cover));
        } else if (water - land > .3f * u::m || rise < -15.f * u::m) {
          view.vista += room / 5.f;
          break;
        }
      }
      view.room += room / 5.f;
    }
    return view;
  }

  namespace {
    enum class Shot { still, travel, follow, ride };
    struct Survey {
      bool driving = false;
      bool framed = false;
      bool busy = false;
      bool far = false;
      bool rest = false;
      bool outside = false;
      bool operator== (const Survey&) const = default;
    };

    using Turn = runtime::Decision<Survey, Shot>;

    Turn::Rule offer (Shot shot, bool Survey::* when) {
      for (;;) {
        const auto s = std::get<Survey> (co_yield Turn::begin ());
        if (!when || s.*when)
          co_yield Turn::offer (shot);
      }
    }

    // An intentional composition defeats a scenic move. The outer
    // margin can still veto holding it, e.g. when walking out of a pan.
    Turn::Rule controls () {
      for (;;) {
        const auto s = std::get<Survey> (co_yield Turn::begin ());
        if (s.framed || s.busy)
          co_yield Turn::veto (
            [] (const Shot& q) { return q == Shot::travel; });
      }
    }

    Turn::Rule keep_in_view () {
      for (;;) {
        const auto s = std::get<Survey> (co_yield Turn::begin ());
        if (s.outside)
          co_yield Turn::veto ([] (const Shot& q) { return q == Shot::still; });
      }
    }

    Turn::Game shots () {
      Turn::Game rules;
      rules.add (controls ());
      rules.add (keep_in_view ());
      rules.add (offer (Shot::ride, &Survey::driving));
      rules.add (offer (Shot::travel, &Survey::far));
      rules.add (offer (Shot::still, &Survey::rest));
      rules.add (offer (Shot::follow, nullptr));
      return rules;
    }

    // Half-frame coordinates with the perspective divide moved to the
    // other side. The resulting measure is linear along each ray from
    // the anchor: dividing by it puts an overshoot exactly on the rim.
    // Leave extra space below the pivot for the walker's legs.
    struct Stage {
      direction_t ahead;
      meters_t distance;
      radians_t elevation;
      grade_t aperture;
      aspect_ratio_t aspect;

      Stage (const AdventureFrame& actor,
             scale_factor_t width,
             const AdventureIntent& intent)
          : ahead (actor.ahead),
            distance (actor.distance * width.numerical_value_in (one)),
            elevation (actor.elevation),
            aperture (std::tan (.5f * intent.field_of_view.numerical_value_in (
                                        u::rad)) *
                      grade[one]),
            aspect (std::clamp (intent.aspect,
                                .45f * aspect_ratio[one],
                                2.15f * aspect_ratio[one])) {}

      scale_factor_t extent (displacement_t d, bool wide = false) const {
        const auto& axis = direction_value (ahead);
        const auto along = dot (displacement_value (d), axis) * u::m;
        const auto across = abs (x_of (d) * axis[2] - z_of (d) * axis[0]);
        const auto rise = y_of (d);
        const auto sine = libm::sin (elevation), cosine = libm::cos (elevation);
        const auto depth = along * cosine - rise * sine;
        const auto up = along * sine + rise * cosine;
        const auto lens = aperture.numerical_value_in (one);
        // On a portrait screen leave the spring room to catch a runner.
        const auto ratio = aspect.numerical_value_in (one);
        const auto side = .48f + .08f * smoothstep (.6f, 1.3f, ratio);
        const auto x = across / ((wide ? .73f : side) * lens * ratio);
        const auto bottom = std::clamp (
          .62f - scalar_value (1.08f * u::m / distance), .24f, .43f);
        const auto y = abs (up) / (lens * (up > meters_t {}
                                             ? (wide ? .64f : .54f)
                                             : bottom * (wide ? 1.24f : 1.f)));
        // A low look can project a long stretch of road into one
        // small patch. The physical limit keeps the view local there.
        const auto reach = std::max (std::max (x, y) - depth,
                                     magnitude (d) / (wide ? 1.13f : .91f));
        return scalar_value (reach / distance) * scale_factor[one];
      }
    };

    position_t offset (position_t p, displacement_t d) {
      return p + quantity_cast<isq::position_vector> (d);
    }
  }

  struct AdventureCamera::Rules {
    Turn game { shots () };
    std::optional<Survey> last;
    Shot shot = Shot::still;
    position_t anchor {};
    position_t previous {};
    displacement_t lead {};
    std::optional<position_t> pin;
    scale_factor_t width = 1.f * scale_factor[one];
    scale_factor_t zoom = 1.f * scale_factor[one];
    speed_t framed_speed {};
    seconds_t pickup {};
    Outlook air;
    bool travelling = false;
    degrees_t lower {};
    radians_t sweep {}, phase {};
    bool walking = true, composed = false, crossing = false;

    Shot select (const Survey& s) {
      if (last != s) {
        shot = game.choose (s);
        last = s;
      }
      return shot;
    }
  };

  AdventureCamera::AdventureCamera () = default;
  AdventureCamera::~AdventureCamera () = default;

  void AdventureCamera::reset () {
    if (m_rules)
      m_rules->last.reset ();
  }

  AdventureView AdventureCamera::update (const AdventureFrame& a,
                                         const AdventureIntent& intent,
                                         seconds_t dt) {
    if (!m_rules)
      m_rules = std::make_unique<Rules> ();
    auto& r = *m_rules;
    dt = std::clamp (dt, seconds_t {}, .1f * u::s);
    const auto smooth = [dt] (damping_t rate) {
      return smoothing_alpha (rate, dt).numerical_value_in (one);
    };
    const auto image = [&] (position_t p) {
      return terrain::nearest_image (p, a.pivot, a.period);
    };
    const auto planar = velocity (x_of (a.velocity), {}, z_of (a.velocity));
    const auto speed = magnitude (planar);
    r.anchor = image (r.anchor);
    // Detect a teleport between steps. A giant can walk 28 metres inside
    // one held composition without ever reaching the edge of the view.
    const displacement_t step = a.pivot - image (r.previous);
    r.previous = a.pivot;
    if (!r.last || a.walking != r.walking || magnitude (step) > 28.f * u::m) {
      if (!r.last || a.walking == r.walking)
        r.width = 1.f * scale_factor[one];
      r.anchor = a.pivot;
      r.walking = a.walking;
      r.lead = {};
      r.pin.reset ();
      r.composed = r.crossing = false;
      r.zoom = intent.zoom;
      r.shot = Shot::still;
      r.pickup = {};
      r.air = intent.landscape.value_or (Outlook {});
      r.travelling = false;
      r.lower = {};
      r.sweep = r.phase = {};
      r.last.reset ();
    }

    auto frame = a;
    frame.elevation -= r.lower.numerical_value_in (u::rad) * u::rad;
    frame.ahead = unit_direction (yawed (direction_value (a.ahead), r.sweep));
    const Stage stage (frame, r.width, intent);
    const auto range = intent.destination
                         ? terrain::torus_offset (plan (a.pivot),
                                                  plan (*intent.destination),
                                                  a.period)
                         : plan_displacement_t {};
    const auto distance = length (range);
    if (!intent.destination) {
      r.pin.reset ();
      r.crossing = false;
    } else if (!r.pin ||
               length (terrain::torus_offset (plan (*r.pin),
                                              plan (*intent.destination),
                                              a.period)) > .5f * u::m) {
      r.pin = intent.destination;
      const auto goal = image (*r.pin);
      // The pin marks the ground. Frame the actor standing there.
      const auto there = at_height (plan (goal), y_of (goal) + 1.35f * u::m);
      r.crossing = distance > .34f * a.distance &&
                   stage.extent (there - r.anchor) > 1.f * scale_factor[one];
      if (r.crossing)
        r.composed = false;
    }
    const bool reframing = intent.framing ||
                           intent.pan != plan_displacement_t {} ||
                           intent.zoom != r.zoom;
    r.zoom = intent.zoom;
    if (intent.looking || reframing) {
      r.framed_speed = speed;
      r.composed = true;
    } else if (!a.walking && abs (speed - r.framed_speed) > 3.3f * u::m / u::s)
      r.composed = false;

    if (a.walking && intent.pan != plan_displacement_t {}) {
      const auto shift =
        displacement (x_of (intent.pan), {}, z_of (intent.pan));
      const displacement_t moved = (r.anchor - a.pivot) + shift;
      const auto size = stage.extent (-moved, true);
      r.anchor =
        offset (a.pivot, moved / std::max (1.f, size.numerical_value_in (one)));
    }

    const displacement_t to_actor = a.pivot - r.anchor;
    const auto edge = stage.extent (to_actor).numerical_value_in (one);
    const auto rolling = r.shot == Shot::follow || r.shot == Shot::travel;
    const auto far = r.crossing && distance > .7f * u::m;
    const auto action = r.select ({
      .driving = !a.walking,
      .framed = r.composed,
      .busy = intent.busy,
      .far = far,
      // After crossing a margin, stay with the walker until they slow.
      // Testing the same edge again would hitch on every other stride.
      .rest = reframing || intent.busy || !rolling ||
              (speed <= .32f * u::m / u::s && (r.composed || edge <= .56f)),
      .outside = r.composed
                   ? stage.extent (to_actor, true) > 1.004f * scale_factor[one]
                   : edge > 1.f,
    });

    const auto motion = speed_value (speed);
    const auto drive = !a.walking;
    const auto glance = intent.vista || intent.busy || r.composed;
    const auto pace =
      drive ? smoothstep (3.f, 19.f, motion) : smoothstep (3.f, 9.5f, motion);
    const auto horizon =
      action == Shot::travel
        ? smoothstep (.31f, 1.45f, scalar_value (distance / a.distance))
        : 0.f;
    const auto open =
      drive
        ? (glance ? 0.f : .19f * pace)
        : std::max (.24f * horizon, action == Shot::still ? 0.f : .27f * pace);
    auto width = (1.f + open) * scale_factor[one];
    if (!r.composed && !intent.busy) {
      // Let the original still shot stand through short errands. Once the
      // hiker has crossed the margin, let the reveal finish at a stop.
      r.travelling |= action != Shot::still || intent.cinematic;
      if (intent.landscape && r.travelling) {
        // Open slowly enough to ride through gaps between trunks. Come in
        // sooner on entering cover. A second spring eases both ends.
        const auto& scene = *intent.landscape;
        const auto rate = (scene.room > r.air.room ? 1.05f : 2.4f) / u::s;
        r.air.room = lerp (r.air.room, scene.room, smoothing_alpha (rate, dt));
        r.air.vista =
          lerp (r.air.vista, scene.vista, smoothing_alpha (.85f / u::s, dt));
        const auto room =
          band (.12f * proportion[one], .88f * proportion[one], r.air.room);
        const auto vista =
          band (.15f * proportion[one], .75f * proportion[one], r.air.vista);
        const auto wide =
          (intent.cinematic ? 1.92f : 1.48f) * scale_factor[one];
        const auto near = (drive ? .87f : .79f) * scale_factor[one];
        width = lerp (near, wide, room) +
                portion (width - 1.f * scale_factor[one], room) +
                portion (.22f * scale_factor[one], vista);
        const auto level = (drive ? 5.f : 9.f) * u::deg;
        const auto lower =
          intent.vista ? degrees_t {}
                       : portion (level, room) + portion (3.f * u::deg, vista);
        r.lower = lerp (r.lower, lower, smoothing_alpha (1.7f / u::s, dt));
        // Sweep the rig, never the steering heading. Only the film crosses
        // the rider's shoulders; ordinary play leaves the azimuth alone.
        if (intent.cinematic) {
          r.phase += .31f * u::rad / u::s * dt;
          const auto arc = lerp (.15f * u::rad, .92f * u::rad, room);
          const auto aim =
            intent.vista ? radians_t {} : arc * libm::cos (r.phase);
          r.sweep = lerp (r.sweep, aim, smoothing_alpha (1.2f / u::s, dt));
        }
      }
      r.width +=
        (width - r.width) * smooth ((width > r.width ? 2.9f : 1.65f) / u::s);
    }

    // The held cursor is itself projected through this camera. Borrow only
    // a fraction of its displacement, never rotate toward the moving ray.
    const auto course = intent.course;
    const auto reach = length (course);
    const auto bias =
      glance || reach <= meters_t {}
        ? displacement_t {}
        : displacement (x_of (course), {}, z_of (course)) *
            std::min (.13f, scalar_value (.18f * a.distance / reach));

    if (drive) {
      const auto time = (glance ? 0.f : .085f * pace) * u::s;
      auto lead = displacement_t (planar * time) + bias;
      const auto span = magnitude (lead);
      if (span > .19f * a.distance)
        lead *= scalar_value (.19f * a.distance / span);
      r.lead += (lead - r.lead) * smooth (3.f / u::s);
      r.anchor = a.pivot;
      // The cruise camera already eases this move. Keep it out of the
      // zoom spring so the player's framing takes over in one tick.
      constexpr auto pullback = .42f * scale_factor[one];
      const auto extra =
        glance ? scale_factor_t {} : portion (pullback, intent.reveal);
      return {
        offset (a.pivot, r.lead), a.velocity, r.width + extra, r.lower, r.sweep
      };
    }
    if (action == Shot::still) {
      r.pickup = {};
      return { r.anchor, {}, r.width, r.lower, r.sweep };
    }

    // Ease the first step into a journey. Follow the intention of the
    // click, not every little obstacle-avoidance turn on the way there.
    auto lead = displacement_t (planar * ((.12f + .10f * pace) * u::s)) + bias;
    if (action == Shot::travel) {
      const auto reach = (.36f + .10f * pace) * a.distance;
      const auto ahead =
        range * std::min (.41f, scalar_value (reach / distance));
      lead = displacement (x_of (ahead), {}, z_of (ahead));
    }
    // The walker ends up opposite the lead. Reserve the outside margin
    // even on a narrow screen or when running away from the lens.
    const auto size = stage.extent (-lead, true).numerical_value_in (one);
    if (size > .85f)
      lead *= .85f / size;
    const auto urgency = smoothstep (.78f, 1.36f, edge);
    const auto rate = (3.4f + 6.f * urgency) / u::s;
    // Carry the anchor with the walker before easing the remaining gap.
    // Otherwise the filter's lag eats the lookahead at a steady stride.
    const auto stride = displacement_t (planar * dt);
    auto travel = stride + (to_actor - stride + lead) * smooth (rate);
    // At a margin the gap can be several metres. Let the lens gain
    // on the actor at half a boom per second rather than swallowing
    // that entire gap at the response rate for small corrections.
    const auto limit = (speed + .49f * a.distance / u::s) * dt;
    const auto span = magnitude (travel);
    if (span > limit)
      travel *= scalar_value (limit / span);
    // Ease both the pivot and its spring's reference velocity out
    // of a held composition. A click asks for a quicker response.
    // Skip the ease as the actor approaches the edge or skis away.
    const auto duration = (action == Shot::travel ? .12f : .37f) * u::s;
    r.pickup = std::min (.37f * u::s, r.pickup + dt);
    const auto gain = std::max ({
      smoothstep (0.f, 1.f, scalar_value (r.pickup / duration)),
      smoothstep (.96f, 1.30f, edge),
      smoothstep (5.5f, 12.f, motion),
    });
    r.anchor = offset (r.anchor, travel * gain);
    return { r.anchor, planar * gain, r.width, r.lower, r.sweep };
  }
}
