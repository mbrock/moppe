#include <moppe/game/sauna_performance.hh>

#include <moppe/game/avatar.hh>
#include <moppe/game/sauna_ladder.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_room.hh>
#include <moppe/render/draw.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace sauna_cast {
    namespace at = sauna_layout;
    constexpr auto mm = .001f * u::m;
    const auto up = unit_direction (Vec3 (0, 1, 0));
    constexpr auto flight = .405f * u::s;
    constexpr auto release = SaunaRoom::contact - flight;
    constexpr auto tail = release + .26f * u::s;

    struct Cabin {
      direction_t x, z;

      explicit Cabin (direction_t lake)
          : x (unit_direction (cross (Vec3 (0, 1, 0), direction_value (lake)))),
            z (lake) {}

      displacement_t world (displacement_t d) const {
        return along (x, x_of (d)) + along (up, y_of (d)) + along (z, z_of (d));
      }

      direction_t world (const Vec3& d) const {
        return unit_direction (normalized (direction_value (x) * d[0] +
                                           direction_value (up) * d[1] +
                                           direction_value (z) * d[2]));
      }
    };

    auto stage (seconds_t t, seconds_t a, seconds_t b) {
      return smoothstep (
        seconds_value (a), seconds_value (b), seconds_value (t));
    }

    auto shift (displacement_t d) {
      return quantity_cast<isq::position_vector> (d);
    }
  }

  SaunaLadle sauna_ladle (seconds_t dip, proportion_t water) {
    using namespace sauna_cast;
    // Keep the bowl inside the bucket until its lip clears the staves.
    // Pitch the handle higher as the water recedes. Then the wrist leads
    // out of the bucket and rolls over on the forward stroke.
    const auto t = seconds_value (dip);
    const auto lift = smoothstep (.608f, .952f, t);
    const auto sweep = smoothstep (.79f, 1.167f, t);
    const auto settle = smoothstep (1.51f, 2.31f, t);
    const auto reach = sweep * (1.f - smoothstep (1.47f, 2.12f, t));
    const auto scoop =
      smoothstep (.38f, .61f, t) * (1.f - smoothstep (.62f, .85f, t));
    const auto tip =
      smoothstep (.895f, 1.225f, t) * (1.f - smoothstep (1.35f, 1.88f, t));
    const auto depth = 1.f - water.numerical_value_in (one);
    const auto bowl =
      at::bucket +
      displacement ((511 * reach - 40 * lift * (1.f - sweep)) * mm,
                    (260 - (56 + 120 * depth) * scoop +
                     lift * (1.f - settle) * (492 + 76 * reach) - 74 * tip) *
                      mm,
                    (-134 * lift * (1.f - settle) - 45 * reach) * mm);
    const auto swing = (90 + 45 * reach + 9 * scoop) * u::deg;
    const auto pitch = ((25 + 30 * depth) * scoop + 29 * tip) * u::deg;
    const auto wrist = (99 * tip) * u::deg;
    const auto grip = Mat4::translation (displacement_value (bowl)) *
                      Mat4::rotation (swing, Vec3 (0, 1, 0)) *
                      Mat4::rotation (pitch, Vec3 (1, 0, 0)) *
                      Mat4::rotation (wrist, Vec3 (0, 0, 1)) *
                      Mat4::translation (-displacement_value (at::bowl));
    const auto fill =
      smoothstep (.54f, .75f, t) * (1.f - stage (dip, release, tail));
    return { grip, fill * proportion[one] };
  }

  bool SaunaPerformance::handling () const {
    return (dip >= seconds_t {} && dip < SaunaRoom::stroke) ||
           stove.active () || pack.moving () || climb.has_value ();
  }

  std::optional<SaunaPerformance>
  sauna_performance (const std::optional<SaunaSite>& site,
                     const SaunaRoom& room,
                     const std::optional<WalkerPose>& walker,
                     plan_extent_t period) {
    if (!walker || !site || (!room.busy () && !room.pack.hanging ()) ||
        walker->swimming)
      return std::nullopt;
    const auto feet = site->local (walker->position, period);
    if (room.climbing ()) {
      const auto phase = room.progress ();
      if ((feet - sauna_ladder::at (phase)).magnitude () > .48f * u::m)
        return {};
      return SaunaPerformance { feet,     site->forward,
                                room.dip, room.heat.water_fill (),
                                {},       room.pack,
                                phase };
    }
    const auto spot = room.pack.moving ()    ? SaunaPack::stance (room.pack.peg)
                      : room.stove.active () ? sauna_layout::hearth_stance
                                             : sauna_layout::stance;
    if ((room.busy () && (feet - spot).magnitude () > .48f * u::m) ||
        feet.magnitude () > 6.f * u::m)
      return std::nullopt;
    return SaunaPerformance { feet,       site->forward,
                              room.dip,   room.heat.water_fill (),
                              room.stove, room.pack };
  }

  namespace sauna_cast {
    auto direction_blend (float amount) {
      return [amount] (direction_t a, direction_t b) {
        const auto v =
          direction_value (a) * (1.f - amount) + direction_value (b) * amount;
        return length2 (v) > 1e-8f ? unit_direction (normalized (v)) : b;
      };
    }

    void from_walk (AvatarSkeleton& body,
                    const AvatarSkeleton& base,
                    blend_weight_t weight) {
      const auto grasp = weight.numerical_value_in (one);
      // The full walking rig has a floating collar and independently rolled
      // hips. Transfer the last millimetres of those offsets on loose hands,
      // before contact, so standing up has no one-frame shoulder pop.
      if (grasp < .12f) {
        const auto loose = 1.f - smoothstep (0, .12f, grasp);
        const auto ease = [loose] (position_t& p, position_t rest) {
          p += (rest - p) * loose;
        };
        ease (body.head, base.head);
        ease (body.neck, base.neck);
        ease (body.chest, base.chest);
        ease (body.waist, base.waist);
        for (int i = 0; i < 2; ++i) {
          ease (body.heel[i], base.heel[i]);
          ease (body.toe[i], base.toe[i]);
          ease (body.hip[i], base.hip[i]);
          ease (body.knee[i], base.knee[i]);
          ease (body.shoulder[i], base.shoulder[i]);
          ease (body.elbow[i], base.elbow[i]);
          ease (body.wrist[i], base.wrist[i]);
        }
      }
    }

    void take (HoldPose& h,
               const AvatarSkeleton& base,
               int i,
               position_t target,
               HandPose hand,
               blend_weight_t weight,
               bool brace) {
      const auto grasp = weight.numerical_value_in (one);
      h.grasp (i, target, hand);
      const auto mix_dir = direction_blend (grasp);
      if (grasp < 1.f) {
        const auto rest = direction_of (
          quantity_cast<isq::displacement> (base.wrist[i] - base.elbow[i]));
        const auto along = mix_dir (rest, hand.fingers);
        const auto back = mix_dir (i ? base.right : -base.right, hand.knuckles);
        const auto& g = direction_value (along);
        const auto& n = direction_value (back);
        const auto normal = n - g * dot (n, g);
        if (length2 (normal) > 1e-8f)
          h.hand[i] = HandPose { along, unit_direction (normalized (normal)) };
      }
      h.wrist[i] = base.wrist[i] + (h.wrist[i] - base.wrist[i]) * grasp;
      // The palms travel with the handle. Take a small remaining reach in
      // the hips, leaving both boots planted throughout the throw.
      const auto span =
        quantity_cast<isq::displacement> (h.wrist[i] - held_shoulder (h, i));
      const auto distance = span.magnitude ();
      if (distance > 508 * mm) {
        // Ease into the weight shift before reaching arm's length.
        const auto excess = distance - 508 * mm;
        const auto give =
          excess < 56 * mm ? excess * (excess / (112 * mm)) : excess - 28 * mm;
        const auto shift_by = shift (along (direction_of (span), give * grasp));
        if (brace)
          h.wrist[i] -= shift_by;
        else
          h.pelvis += shift_by;
      }
    }

    AvatarSkeleton stoke (const AvatarSkeleton& base,
                          const WalkerPose& walker,
                          const SaunaPerformance& action) {
      const auto& g = action.stove;
      const auto t = seconds_value (g.age);
      const auto end = seconds_value (g.duration ());
      const auto settle =
        smoothstep (0, .42f, t) * (1.f - smoothstep (end - .42f, end, t));
      if (settle == 0.f)
        return base;
      const Cabin cabin (action.lake);
      const auto fire = stove_motion (g);
      const auto grip = fire.grip - action.feet;
      const auto x = x_of (grip), z = z_of (grip);
      const auto low =
        1.f - smoothstep (.14f, .40f, meters_value (y_of (fire.grip)));
      const auto arc =
        std::atan2 (meters_value (x), meters_value (-z)) * u::rad;
      const auto yaw =
        std::clamp (arc - .54f * u::rad, -.39f * u::rad, 1.25f * u::rad);
      const auto face =
        cabin.world (Vec3 (libm::sin (yaw), 0, -libm::cos (yaw)));
      const auto turn = direction_blend (settle);
      HoldPose h;
      h.body = base.body;
      h.facing = turn (base.forward, face);
      h.lean = (.035f + (.905f + .34f * low) * settle) * u::rad;
      h.sole = base.forward;
      // Let the hips follow the rack a little but leave room for the open
      // door. One hand bears weight on the near knee through the squat.
      // Tuck the near knee in as the end of the split passes the thigh.
      // Let the hips follow without lifting either toe off the floor.
      const auto aside =
        g.action == SaunaAction::feed
          ? smoothstep (1.18f, 1.42f, t) * (1.f - smoothstep (1.75f, 2.03f, t))
          : 0.f;
      const auto lean = .1f * x + (-68 + 180 * low - 132 * aside) * mm;
      h.pelvis = base.pelvis +
                 shift (cabin.world (displacement (
                          lean, (-430 - 5 * low) * mm, .03f * z + 80 * mm)) *
                        settle);
      const auto aim =
        cabin.world (Vec3 (meters_value (x), -.76f, meters_value (z) - .22f));
      h.gaze = direction_value (turn (base.head_forward, aim));
      const auto side = unit_direction (
        cross (direction_value (up), direction_value (h.facing)));
      const auto ahead = cabin.world (
        Vec3 (libm::sin (arc), -.43f - .34f * low, -libm::cos (arc)));
      const auto outside = unit_direction (
        normalized (cross (direction_value (ahead), direction_value (up))));
      take (h,
            base,
            0,
            walker.position + shift (cabin.world (grip)),
            { ahead, outside },
            settle * blend_weight[one]);
      h.wrist[1] = base.wrist[1];
      h.relax[1] =
        base.relax[1] + (.68f * blend_weight[one] - base.relax[1]) * settle;
      for (int i = 0; i < 2; i++) {
        const auto sign = i ? 1.f : -1.f;
        // Roll onto the balls of the feet to squat. The toes never slide.
        const auto tilt = ((i ? .84f : .63f) + .08f * low) * settle * u::rad;
        const auto c = libm::cos (tilt), s = libm::sin (tilt);
        h.foot_pitch[i] = -tilt;
        constexpr auto rise = avatar_size::ankle_height;
        h.ankle[i] =
          base.toe[i] + shift (along (h.sole, rise * s - 190 * mm * c) +
                               along (up, rise * c + 190 * mm * s));
        h.knee_pole[i] = direction_value (cabin.world (
          Vec3 (i ? -.62f : -.09f - .44f * aside, .22f + .57f * low, -1.f)));
        const auto pole = direction_value (side) * (.9f * sign) -
                          direction_value (h.facing) - Vec3 (0, .15f, 0);
        const auto elbow =
          position_value (base.elbow[i]) - position_value (base.shoulder[i]);
        h.elbow_pole[i] = elbow * (1.f - settle) + pole * (.22f * settle);
      }
      // Brace the other palm on the outside of the bent knee. Let it
      // slide away when the far side of the rack draws the shoulder back.
      const auto knee = pose_holding (h).knee[1];
      const auto brace =
        knee + shift (cabin.world (displacement (-88 * mm, 85 * mm, -18 * mm)));
      take (h,
            base,
            1,
            brace,
            { cabin.world (Vec3 (0, -.32f, -1)),
              cabin.world (Vec3 (-.74f, .74f, -.2368f)) },
            settle * blend_weight[one],
            true);
      auto body = pose_holding (h);
      body.eyes_closed = base.eyes_closed;
      body.scarf_pitch = base.scarf_pitch + .22f * settle * u::rad;
      body.strap_swing = base.strap_swing + .31f * settle * u::rad;
      body.pack_roll = base.pack_roll - .065f * settle * u::rad;
      from_walk (body, base, settle * blend_weight[one]);
      return body;
    }
  }

  static AvatarSkeleton tend_heat (const WalkerPose& walker,
                                   seconds_t time,
                                   const SaunaPerformance& pour) {
    using namespace sauna_cast;
    const auto base = pose_on_ground (walker, time, false, nullptr);
    if (pour.stove.active ())
      return sauna_cast::stoke (base, walker, pour);
    const auto t = seconds_value (pour.dip);
    const auto grasp =
      smoothstep (0, .38f, t) *
      (1.f - stage (pour.dip, 2.31f * u::s, SaunaRoom::stroke));
    if (grasp <= 0.f)
      return base;
    const auto swing =
      smoothstep (.67f, 1.12f, t) * (1.f - smoothstep (1.51f, 2.14f, t));
    const auto bend =
      1.f - smoothstep (.60f, .97f, t) + smoothstep (1.75f, 2.30f, t);
    const auto flinch =
      stage (pour.dip, SaunaRoom::contact, SaunaRoom::contact + .18f * u::s) *
      (1.f - smoothstep (1.51f, 1.88f, t));
    const Cabin cabin (pour.lake);
    const auto mix_dir = direction_blend (grasp);
    HoldPose h;
    h.body = base.body;
    h.facing =
      mix_dir (base.forward, cabin.world (Vec3 (-.17f + 1.21f * swing, 0, -1)));
    const auto side =
      unit_direction (cross (direction_value (up), direction_value (h.facing)));
    h.sole = base.forward;
    h.lean = (.035f + grasp * (.28f + .56f * bend - .21f * flinch)) * u::rad;
    h.pelvis = base.pelvis + shift (cabin.world (displacement (
                                      (-45 * bend + 46 * swing) * mm,
                                      (-90 - 94 * bend + 41 * flinch) * mm,
                                      (-38 - 42 * swing + 76 * flinch) * mm)) *
                                    grasp);
    h.gaze = direction_value (mix_dir (
      base.head_forward,
      cabin.world (Vec3 (
        -.19f + 1.18f * swing, -.4f - 1.67f * bend + .54f * flinch, -1))));
    const auto ladle = sauna_ladle (pour.dip, pour.water);
    const auto target =
      walker.position +
      shift (cabin.world (displacement (ladle.grip.transform_point (Vec3 ())) -
                          pour.feet));
    // Roll the knuckles with the shaft. Projecting the forearm onto the
    // shaft here would flip the wrist as they align on the upswing.
    const auto fingers =
      cabin.world (ladle.grip.transform_vector (Vec3 (.86f, -.51f, 0)));
    const auto knuckles =
      cabin.world (ladle.grip.transform_vector (Vec3 (.51f, .86f, 0)));
    take (h, base, 1, target, { fingers, knuckles }, grasp * blend_weight[one]);
    h.wrist[0] =
      held_shoulder (h, 0) +
      shift (along (up, (-475 + 176 * flinch) * mm) -
             along (side, (104 + 86 * swing) * mm) +
             along (h.facing, (70 + 152 * flinch - 162 * swing) * mm));
    h.wrist[0] = base.wrist[0] + (h.wrist[0] - base.wrist[0]) * grasp;
    h.relax[0] =
      base.relax[0] + (.42f * blend_weight[one] - base.relax[0]) * grasp;
    for (int i = 0; i < 2; ++i) {
      const auto s = i ? 1.f : -1.f;
      h.ankle[i] = base.ankle[i];
      h.knee_pole[i] = direction_value (base.forward) +
                       direction_value (base.right) * (.22f * s);
      h.elbow_pole[i] = direction_value (side) * (.82f * s) -
                        direction_value (h.facing) * .68f - Vec3 (0, .88f, 0);
      const auto elbow =
        position_value (base.elbow[i]) - position_value (base.shoulder[i]);
      h.elbow_pole[i] =
        elbow * (1.f - grasp) + h.elbow_pole[i] * (.21f * grasp);
    }
    auto body = pose_holding (h);
    for (int i = 0; i < 2; ++i) {
      body.heel[i] = base.heel[i];
      body.toe[i] = base.toe[i];
    }
    from_walk (body, base, grasp * blend_weight[one]);
    body.eyes_closed =
      std::max (base.eyes_closed, .63f * flinch * blend_weight[one]);
    body.scarf_pitch = base.scarf_pitch + h.lean * (.2f * grasp);
    body.strap_swing = base.strap_swing + h.lean * (.37f * grasp);
    body.pack_roll = base.pack_roll - .08f * swing * u::rad;
    return body;
  }

  AvatarSkeleton pose_sauna_performance (const WalkerPose& walker,
                                         seconds_t time,
                                         const SaunaPerformance& action) {
    if (action.climb)
      return sauna_ladder::pose (
        walker, action.lake, *action.climb, time, &action);
    if (action.pack.moving ())
      return pose_sauna_pack (walker, time, action);
    auto body = tend_heat (walker, time, action);
    if (const auto hook = sauna_hook (walker.position, &action)) {
      body.wearing_pack = false;
      body.loose_pack = hook;
    }
    return body;
  }

  namespace sauna_cast {
    // Every parcel leaves the moving lip at its own instant. Solve for
    // the initial velocity that hits the stones under normal gravity.
    // The foremost parcel is the one that cues impact, heat and sound.
    displacement_t travel (displacement_t start,
                           displacement_t finish,
                           seconds_t age,
                           seconds_t duration) {
      constexpr auto gravity = 9.81f * u::m / u::s / u::s;
      const auto lift = .5f * gravity * age * (duration - age);
      return start + (finish - start) * scalar_value (age / duration) +
             along (up, lift);
    }

    displacement_t lip (seconds_t emit) {
      // Beyond the rim the launch point no longer depends on the water
      // level. The bucket loses a serving on impact, mid-flight.
      const auto bowl = sauna_ladle (emit, {});
      const auto p = at::bowl + displacement (-38 * mm, 42 * mm, 54 * mm);
      return displacement (bowl.grip.transform_point (displacement_value (p)));
    }

    struct Stream {
      render::DrawList& dl;
      const FrameView& frame;
      const Cabin& cabin;

      direction_t edge (displacement_t segment) const {
        const auto side = cross (displacement_value (segment),
                                 direction_value (frame.camera.forward));
        return length2 (side) > 1e-12f ? unit_direction (normalized (side))
                                       : frame.camera.up;
      }

      void band (displacement_t a,
                 displacement_t b,
                 displacement_t left,
                 displacement_t right,
                 DisplayColor colour,
                 proportion_t alpha) const {
        dl.color (colour, alpha);
        dl.vertex (a - left);
        dl.vertex (a + left);
        dl.vertex (b + right);
        dl.vertex (b - right);
      }

      void thread (seconds_t t) const {
        const auto first = std::max (t - flight, release);
        const auto last = std::min (t, tail);
        if (last <= first)
          return;
        const auto at_time = [&] (seconds_t emit) {
          return cabin.world (
            travel (lip (emit), at::water_strike, t - emit, flight));
        };
        auto a = at_time (first);
        displacement_t prior {};
        // Translucent body and a bright sliver of reflected light on one
        // rim. Vary width by emission time so it follows the actual water.
        for (int i = 1; i <= 16; ++i) {
          const auto emit = first + (last - first) * (i / 16.f);
          const auto b = at_time (emit);
          const auto s = scalar_value ((emit - release) / (tail - release));
          const auto width =
            (5.f + 46 * s * (1.f - s) + 2.4f * libm::sin (31.f * s * u::rad)) *
            mm;
          auto next = along (edge (b - a), width);
          if (i == 1)
            prior = next;
          if (dot (displacement_value (prior), displacement_value (next)) < 0.f)
            next = -next;
          band (
            a, b, prior, next, { .48f, .81f, .98f }, .56f * proportion[one]);
          band (a + prior * .58f,
                b + next * .58f,
                prior * .31f,
                next * .31f,
                { .94f, .99f, 1.f },
                .94f * proportion[one]);
          prior = next;
          a = b;
        }
      }

      void scatter (seconds_t t, bool bounce) const {
        // A little spray separates in flight. A second much shorter
        // fan scatters from the stones, below the steam.
        for (int i = 0; i < 16; ++i) {
          const auto emit = release + (tail - release) * ((i + .4f) / 16.f);
          const auto age = t - emit - (bounce ? flight : seconds_t {});
          const auto angle = i * 2.39996f * u::rad;
          const auto span =
            (bounce ? .25f : seconds_value (flight) + .05f) * u::s +
            .063f * libm::sin (angle * 1.7f) * u::s;
          if (age <= seconds_t {} || age >= span)
            continue;
          const auto start = bounce ? at::water_strike : lip (emit);
          const auto to =
            at::water_strike + displacement (143 * mm * libm::cos (angle),
                                             0 * mm,
                                             119 * mm * libm::sin (angle));
          const auto bead = [&] (seconds_t stamp) {
            return cabin.world (travel (start, to, stamp, span));
          };
          const auto a = bead (std::max (seconds_t {}, age - .010f * u::s));
          const auto b = bead (age);
          const auto radius = (4 + (i % 5)) * mm;
          const auto side = along (edge (b - a), radius);
          const auto glint = i % 4 ? DisplayColor (.83f, .96f, 1.f)
                                   : DisplayColor (1.f, .87f, .66f);
          const auto fade = 1.f - stage (age, span * .77f, span);
          band (a, b, side * .36f, side, glint, fade * .93f * proportion[one]);
        }
      }
    };
  }

  void draw_sauna_water (render::DrawList& dl,
                         const SaunaSite& site,
                         const SaunaRoom& room,
                         const FrameView& frame) {
    using namespace sauna_cast;
    if (room.dip < release || room.dip >= tail + flight + .32f * u::s)
      return;
    const auto old = dl.state ();
    dl.push ();
    dl.translate (site.at);
    dl.plain ();
    dl.lit (false);
    dl.fogged (true);
    render::DrawState state;
    state.blend = true;
    state.cull = false;
    state.depth_write = false;
    dl.state (state);
    dl.begin (render::Prim::Quads);
    const Cabin cabin (site.forward);
    const Stream stream { dl, frame, cabin };
    stream.thread (room.dip);
    stream.scatter (room.dip, false);
    stream.scatter (room.dip, true);
    dl.end ();
    dl.state (old);
    dl.lit (true);
    dl.pop ();
  }
}
