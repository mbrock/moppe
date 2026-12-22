#include <moppe/game/riga_fx.hh>

#include <moppe/game/camp.hh>
#include <moppe/game/companion.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/hola_play.hh>
#include <moppe/game/player_render.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/hola.hh>
#include <moppe/shared/model_mesh.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game::riga {
  namespace {
    const auto up = unit_direction (Vec3 (0, 1, 0));
    constexpr auto aqua = DisplayColor (.09f, .79f, 1.f);
    constexpr auto coral = DisplayColor (1.f, .16f, .25f);

    // Low on the kick, then open out on the off beat. Keep well away
    // from a strobe even when the gain of the music changes.
    scale_factor_t pulse (seconds_t elapsed, int side) {
      const auto phase = PI * u::rad * scalar_value (elapsed / beat);
      const auto wave = .5f + .5f * side * libm::cos (phase);
      return (.46f + .64f * wave * wave) * scale_factor[one];
    }

    displacement_t loudspeaker (int side, int row) {
      constexpr std::array heights { .583f, 1.445f, 2.244f, 2.578f };
      const auto treble = row > 1;
      const auto x = (treble ? -.131f : -.39f) + .014f * side;
      const auto z = side * 1.745f - (treble ? .001f : .003f);
      return displacement (Vec3 (x, heights[row], z));
    }

    void equalizer (render::DrawList& dl, RigaFrame bus, seconds_t elapsed) {
      dl.push ();
      dl.mult (model_mesh::body_frame (bus.at, bus.forward, up));
      dl.lit (false);
      for (int side : { -1, 1 }) {
        const auto level = pulse (elapsed, side);
        dl.color (scale_display (side < 0 ? aqua : coral, level));
        for (int i = 0; i < 4; ++i) {
          dl.push ();
          dl.translate (loudspeaker (side, i));
          dl.rotate (-PI * .5f * u::rad, up);
          dl.torus (.009f * u::m, (i > 1 ? .164f : .292f) * u::m, 4, 24);
          dl.pop ();
        }
        // Meter lights run down the middle of the DJ's mixer.
        dl.push ();
        dl.translate (mixer + displacement (Vec3 (0, .046f, .035f * side)));
        for (int n = 0; n < 8; ++n) {
          if (n > level.numerical_value_in (one) * 7.f)
            break;
          dl.color (n < 5 ? aqua : coral);
          dl.push ();
          dl.translate (displacement (Vec3 (.025f * (n - 4), 0, 0)));
          dl.scale (.78f, .48f, 2.2f);
          dl.cube (.017f * u::m);
          dl.pop ();
        }
        dl.pop ();
      }
      dl.lit (true);
      dl.pop ();
    }

    // Keep an ember bed on the iron sill after the flame dies down.
    // A few glowing seams make the source of the light visible even
    // from a sharp angle at the hatch.
    void grate (render::DrawList& dl,
                const RigaFrame& room,
                const Sauna& stove,
                seconds_t time) {
      dl.push ();
      dl.mult (model_mesh::body_frame (room.at, room.forward, up));
      dl.translate (firebox);
      dl.lit (true);
      dl.material (.24f, .84f, .03f);
      dl.color (.097f, .071f, .058f);
      dl.push ();
      dl.translate (displacement (Vec3 (0, -.235f, .035f)));
      dl.scale (.61f, .036f, .15f);
      dl.cube (1.f * u::m);
      dl.pop ();
      dl.lit (false);
      const auto fire = std::max (.84f * stove.flame, stove.embers);
      const auto warmth = fire.numerical_value_in (one);
      for (int i = 0; i < 17; ++i) {
        const auto flicker =
          libm::sin (i * 3.42f * u::rad + time * (6.3f * u::rad / u::s));
        const auto glow = (.81f + .18f * flicker) * warmth;
        dl.color (.12f + .87f * glow, .069f + .45f * glow * glow, .04f);
        dl.push ();
        dl.translate (displacement (Vec3 ((i % 9 - 4) * .063f,
                                          -.195f + .012f * (i % 3),
                                          i < 9 ? .033f : .07f)));
        dl.scale (1.39f, .85f, .93f);
        dl.sphere (.033f * u::m, 5, 4);
        dl.pop ();
      }
      dl.plain ();
      dl.pop ();
    }

    // One crease up each leaf catches the light as the plant turns.
    void leaf (render::DrawList& dl, radians_t angle, meters_t y, int i) {
      const auto radial =
        unit_direction (Vec3 (libm::cos (angle), 0, libm::sin (angle)));
      const auto span =
        unit_direction (Vec3 (-libm::sin (angle), 0, libm::cos (angle)));
      const auto base = along (up, y);
      const auto mid =
        base + along (radial, .104f * u::m) + along (up, .034f * u::m);
      const auto end =
        base + along (radial, .205f * u::m) - along (up, .019f * u::m);
      dl.color (i % 2 ? DisplayColor (.228f, .443f, .104f)
                      : DisplayColor (.301f, .518f, .117f));
      for (int side : { -1, 1 }) {
        const auto edge =
          mid + along (span, side * .054f * u::m) - along (up, .026f * u::m);
        const auto section = [&] (displacement_t left, displacement_t right) {
          auto n = normalized (cross (displacement_value (left - edge),
                                      displacement_value (right - edge)));
          dl.normal (n[1] > 0 ? n : -n);
          dl.vertex (left);
          dl.vertex (edge);
          dl.vertex (right);
        };
        section (base, mid);
        section (mid, end);
      }
    }

    void tomatoes (render::DrawList& dl,
                   const RigaFrame& bed,
                   const TomatoBed& crop,
                   play_time_t now,
                   bool detail) {
      const auto picked = seconds_between (now, crop.picked);
      const auto progress =
        std::lerp (1.f,
                   crop.ripe.numerical_value_in (one),
                   smoothstep (.46f, .96f, seconds_value (picked)));
      const auto height = (.36f + .26f * progress) * u::m;
      dl.push ();
      dl.mult (model_mesh::body_frame (bed.at, bed.forward, up));
      render::DrawState leaves;
      leaves.cull = false;
      dl.state (leaves);
      dl.lit (true);
      for (int j = 0; j < 6; ++j) {
        dl.push ();
        dl.translate (
          displacement (Vec3 (.36f * (j % 3 - 1), 0, j >= 3 ? -.185f : .185f)));
        const auto top = height * (1.f - .053f * ((j * 17) % 4));
        dl.material (0.f, .76f, .07f);
        dl.color (.188f, .349f, .071f);
        dl.push ();
        dl.rotate (-PI * .5f * u::rad, 1, 0, 0);
        dl.cone (.011f * u::m, top, 5, 1);
        dl.pop ();
        dl.begin (render::Prim::Triangles);
        const int tiers = detail ? 10 : 6;
        for (int i = 0; i < tiers; ++i) {
          const auto y = top * (.17f + .80f * i / tiers);
          const auto angle = (2.40f * i + .93f * j) * u::rad;
          leaf (dl, angle, y, i + j);
        }
        dl.end ();
        dl.material (.01f, .35f, .31f);
        for (int i = 0; i < (detail ? 5 : 3); ++i) {
          const auto angle = (i * 2.4f + .67f * j) * u::rad;
          const auto size = (.019f + .022f * progress) * u::m;
          const auto growth = smoothstep (.42f, .95f, progress - .026f * i);
          const auto fruit = mix_display ({ .52f, .66f, .13f },
                                          { .862f, .128f, .049f },
                                          growth * blend_weight[one]);
          dl.color (fruit);
          dl.push ();
          dl.translate (
            displacement (Vec3 (.067f * libm::cos (angle),
                                meters_value (top) * (.44f + .091f * i),
                                .067f * libm::sin (angle))));
          dl.scale (1.05f, .94f, 1.f);
          dl.sphere (size, detail ? 8 : 5, detail ? 5 : 3);
          if (detail) {
            dl.color (.18f, .31f, .072f);
            dl.translate (displacement (meters_t {}, size, meters_t {}));
            dl.scale (.64f, .33f, .66f);
            dl.sphere (.018f * u::m, 5, 3);
          }
          dl.pop ();
        }
        dl.pop ();
      }
      dl.plain ();
      dl.state (render::DrawState ());
      dl.pop ();
    }
  }

  namespace {
    Handwork rider (const GameLogicState& logic,
                    const KalnaSite& plot,
                    const WalkerPose& walker,
                    const WorldGround& ground,
                    seconds_t time) {
      const auto& play = logic.m_riga.yard;
      const auto running = play.pushing;
      const auto path =
        running ? yard::barrow (plot, play) : yard::slide (plot, play.ride);
      const auto f = path.forward, side = path.across ();
      const auto ahead = direction_value (f);
      const auto right = direction_value (side);
      auto footing = walker_footing (ground, walker);
      footing.origin = walker.position;
      const auto body = pose_avatar (
        local_walker (walker, walker.position), time, false, footing);
      const auto where = [&] (meters_t x, meters_t y, meters_t z) {
        return position_t {} +
               quantity_cast<isq::position_vector> (
                 along (side, x) + along (up, y) + along (f, z));
      };
      HoldPose h;
      h.body = body.body;
      h.facing = h.sole = f;
      h.gaze = ahead - Vec3 (0, running ? .09f : .155f, 0);
      if (running) {
        // Grips and frame pivot together about the loaded wheel.
        const auto target = terrain::nearest_image (
          yard::handles (path, play).at, walker.position, ground.period ());
        const auto grip = position_t {} + quantity_cast<isq::position_vector> (
                                            target - walker.position);
        h.pelvis = body.pelvis;
        position_t grips[2];
        for (int i = 0; i < 2; ++i) {
          const auto sign = i ? 1.f : -1.f;
          grips[i] = grip + quantity_cast<isq::position_vector> (
                              along (side, sign * .260f * u::m));
          h.ankle[i] = body.ankle[i];
          h.knee_pole[i] = ahead + right * (.16f * sign);
          h.elbow_pole[i] = -ahead + right * (.48f * sign);
        }
        hold_handlebars (h, grips, .275f * u::rad);
      } else {
        const auto t = seconds_value (play.ride);
        const auto sitting =
          smoothstep (0, .51f, t) * (1.f - smoothstep (1.85f, 2.64f, t));
        const auto raised =
          smoothstep (.42f, .98f, t) * (1.f - smoothstep (1.44f, 1.86f, t));
        const auto deck = yard::platform (plot);
        const auto pos = deck.local (path.at, ground.period ());
        const auto reach = (.085f + sitting * .565f) * u::m;
        const auto ahead_y = yard::slide_height (x_of (pos) + reach);
        const auto boot =
          (.089f + .068f * sitting) * u::m + (ahead_y - y_of (pos)) * sitting;
        const auto hip = (.927f - .802f * sitting) * u::m;
        h.pelvis = where ({}, hip, {});
        h.lean = (.08f - .27f * raised +
                  .48f * smoothstep (1.72f, 1.89f, t) * sitting) *
                 u::rad;
        for (int i = 0; i < 2; ++i) {
          const auto sign = i ? 1.f : -1.f;
          h.wrist[i] = where ((.28f + .31f * raised) * sign * u::m,
                              hip + (-.034f + .82f * raised) * u::m,
                              (.18f - .33f * raised) * u::m);
          h.ankle[i] = where (.108f * sign * u::m, boot, reach);
          h.foot_pitch[i] = (.72f - .38f * raised) * sitting * u::rad;
          h.knee_pole[i] = ahead * (1.f - sitting) + Vec3 (0, sitting, 0);
          h.elbow_pole[i] = right * sign - ahead * .51f;
          h.relax[i] = .83f * blend_weight[one];
        }
      }
      auto pose = pose_holding (h);
      pose.eyes_closed = body.eyes_closed;
      return {
        pose, running ? RigaAction::lift : RigaAction::slide, play.ride, {}, f
      };
    }
  }

  // Bring the trunk forward first, plant both feet and let the arm
  // solver limit the reach. The tomato follows the actual grip back
  // to the mouth. Walking away returns control to the free gait.
  std::optional<Handwork> handling (const GameLogicState& logic,
                                    const RigaSites& sites,
                                    const WorldGround& ground,
                                    const FrameActors& actors,
                                    seconds_t time) {
    if (!actors.walker || actors.preview_time || logic.m_camp.resting)
      return {};
    const auto& walker = *actors.walker;
    if (sites.kalna && (logic.m_riga.yard.sliding || logic.m_riga.yard.pushing))
      return rider (logic, *sites.kalna, walker, ground, time);
    if (const auto& water = logic.m_riga.water;
        sites.kalna && (water.gesture || water.carrying ()) &&
        !walker.swimming && !walker.holding_phone) {
      auto footing = walker_footing (ground, walker);
      footing.origin = walker.position;
      auto body = pose_avatar (
        local_walker (walker, walker.position), time, false, footing);
      irrigation::pose (
        body, walker, water, sites.kalna->water, ground.period ());
      return Handwork {
        body, RigaAction::irrigate, water.elapsed, {}, walker.heading
      };
    }
    if (!walker.grounded || walker.swimming || walker.holding_phone ||
        walker.rod || walker.rope_end || walker.hose ||
        walker.stride_speed > .56f * u::m / u::s ||
        (walker.canteen && walker.canteen->mode != CanteenPose::Mode::carrying))
      return {};

    const auto& play = logic.m_riga;
    const auto now = logic.m_total_time;
    auto latest = play_time (-1.);
    auto action = RigaAction::light;
    seconds_t duration {};
    position_t point {};
    const auto reach = [&] (play_time_t at,
                            RigaAction task,
                            seconds_t span,
                            const RigaFrame& frame,
                            displacement_t grip) {
      if (at > latest && at <= now && seconds_between (now, at) < span) {
        latest = at;
        action = task;
        duration = span;
        point = frame.world (grip);
      }
    };
    if (const auto& f = sites.fukusima) {
      if (play.playing)
        reach (
          play.downbeat, RigaAction::start_record, 3.68f * u::s, f->bus, mixer);
      reach (play.loaded, RigaAction::feed, 1.21f * u::s, f->sauna, firebox);
      reach (
        play.pit.lit, RigaAction::light_pit, 1.37f * u::s, f->fire, hearth);
    }
    if (const auto& k = sites.kalna)
      for (std::size_t i = 0; i < play.beds.size (); ++i) {
        const auto& bed = play.beds[i];
        if (seconds_between (now, std::max (bed.watering, bed.picked)) >
            2.2f * u::s)
          continue;
        const auto f = tomato_bed (*k, i);
        reach (bed.watering, RigaAction::water, 2.2f * u::s, f, {});
        reach (bed.picked,
               RigaAction::harvest,
               2.12f * u::s,
               f,
               displacement (Vec3 (0, .34f, 0)));
      }
    if (latest < play_time (0.))
      return {};
    const auto age = seconds_between (now, latest);
    const auto t = seconds_value (age);
    const auto ease = smoothstep (0, .44f, t) *
                      smoothstep (0, .4f, seconds_value (duration - age));
    if (ease <= 0.f)
      return {};
    const auto target =
      terrain::nearest_image (point, walker.position, ground.period ()) -
      walker.position;
    const auto flat = displacement (x_of (target), meters_t {}, z_of (target));
    if (flat.magnitude () < .25f * u::m || target.magnitude () > 2.65f * u::m)
      return {};
    const auto facing = unit_direction (normalized (displacement_value (flat)));
    const auto& aim = direction_value (facing);
    const auto& heading = direction_value (walker.heading);
    if (dot (aim, heading) < -.45f)
      return {};

    const bool music = action == RigaAction::start_record;
    const bool water = action == RigaAction::water;
    const bool pick = action == RigaAction::harvest;
    const bool low = action == RigaAction::light_pit;
    const auto bite = pick ? smoothstep (.65f, 1.31f, t) : 0.f;
    const auto down = ease * (1.f - bite);
    const auto sway =
      music ? libm::sin (PI * u::rad * scalar_value (age / beat)) : 0.f;
    auto footing = walker_footing (ground, walker);
    footing.origin = walker.position;
    const auto& basket = logic.m_basket;
    const auto base = pose_avatar (local_walker (walker, walker.position),
                                   time,
                                   basket.used < basket.picked.size (),
                                   footing);
    HoldPose h;
    h.body = base.body;
    h.facing =
      unit_direction (normalized (heading * (1.f - ease) + aim * ease));
    h.sole = base.forward;
    const auto& forward = direction_value (h.facing);
    const auto right =
      unit_direction (normalized (cross (Vec3 (0, 1, 0), forward)));
    const auto drop = water ? .056f : music ? .075f : low ? .34f : .224f;
    const auto lean = water ? .39f : music ? .61f : low ? 1.f : .89f;
    h.lean = (.03f + down * (lean + .058f * sway)) * u::rad;
    h.pelvis =
      base.pelvis + quantity_cast<isq::position_vector> (
                      along (up, -(drop + .033f * sway) * down * u::m) +
                      along (facing, .078f * down * u::m));
    h.gaze = forward + Vec3 (0, -.77f * down, 0);
    for (int i = 0; i < 2; ++i) {
      const auto side = i ? 1.f : -1.f;
      h.ankle[i] = base.ankle[i];
      h.knee_pole[i] = forward + direction_value (right) * (.31f * side);
      h.elbow_pole[i] = direction_value (right) * (.88f * side) -
                        forward * .7f - Vec3 (0, .55f, 0);
      h.wrist[i] = base.wrist[i];
      h.relax[i] = base.relax[i];
    }
    // Leave room between the chest and the handle. On the deck, sweep
    // the faders and dip the shoulder on alternate kicks.
    const auto height = water ? 1.25f * u::m : y_of (target) + .065f * u::m;
    const auto reach_to =
      water ? .62f * u::m
            : std::min (flat.magnitude () * (music ? .85f : .8f), .89f * u::m);
    const auto across = (water   ? .16f
                         : music ? .047f + .20f * sway
                                 : .073f) *
                        u::m;
    auto palm = position_t {} + quantity_cast<isq::position_vector> (
                                  along (facing, reach_to) +
                                  along (up, height) + along (right, across));
    if (bite > 0.f) {
      const auto mouth =
        base.head + quantity_cast<isq::position_vector> (
                      along (facing, .155f * u::m) - along (up, .053f * u::m));
      palm += (mouth - palm) * bite;
    }
    const auto fingers = unit_direction (normalized (
      forward * (1.f - .91f * bite) + Vec3 (0, -.5f + 1.32f * bite, 0)));
    sauna_cast::take (
      h, base, 1, palm, { fingers, right }, ease * blend_weight[one], true);
    auto body = pose_holding (h);
    // Interpolate limb directions during the release so the forearm
    // keeps its length even on the way back from the mouth.
    release_shoulders (
      body, base, (1.f - smoothstep (0, .13f, ease)) * proportion[one]);
    body.eyes_closed = base.eyes_closed;
    body.mouth_open =
      bite * (1.f - smoothstep (1.42f, 1.58f, t)) * blend_weight[one];
    return Handwork { body, action, age, target, facing };
  }

  void props (render::DrawList& dl, position_t feet, const Handwork& work) {
    const auto water = work.action == RigaAction::water;
    const auto t = seconds_value (work.age);
    if (!water && (work.action != RigaAction::harvest || t < .48f || t > 1.5f))
      return;
    const auto hand = hand_grip (work.body, 1);
    dl.push ();
    dl.translate (feet);
    dl.push ();
    dl.mult (model_mesh::body_frame (hand, work.facing, up));
    dl.lit (true);
    if (water) {
      const auto open =
        smoothstep (0, .31f, t) * (1.f - smoothstep (1.86f, 2.2f, t));
      dl.scale (open * scale_factor[one]);
      const auto tilt = .75f * smoothstep (.27f, .62f, t) *
                        (1.f - smoothstep (1.59f, 1.9f, t)) * u::rad;
      dl.rotate (tilt, 1, 0, 0);
      dl.material (.32f, .38f, .16f);
      dl.color (.054f, .49f, .43f);
      const auto a = position (Vec3 (0, -.32f, 0));
      const auto b = position (Vec3 (0, -.108f, 0));
      const auto spout = position (Vec3 (0, -.045f, .46f));
      dl.begin (render::Prim::Triangles);
      render::tube (dl, a, b, .115f * u::m, 18);
      render::tube (
        dl, position (Vec3 (0, -.24f, .071f)), spout, .021f * u::m, 10);
      dl.end ();
      dl.color (.93f, .72f, .27f);
      dl.push ();
      dl.translate (spout);
      dl.scale (1.25f, 1.25f, .65f);
      dl.sphere (.038f * u::m, 10, 7);
      dl.pop ();
      dl.push ();
      dl.translate (b);
      dl.torus (.012f * u::m, .108f * u::m, 7, 18);
      dl.rotate (.5f * PI * u::rad, 1, 0, 0);
      dl.torus (.008f * u::m, .112f * u::m, 6, 18);
      dl.pop ();
      dl.pop ();
      dl.color (.55f, .82f, 1.f);
      dl.material (.01f, .18f, .63f);
      const auto y = -.045f * libm::cos (tilt) - .46f * libm::sin (tilt);
      const auto z = -.045f * libm::sin (tilt) + .46f * libm::cos (tilt);
      const auto nozzle =
        hand + quantity_cast<isq::position_vector> (
                 along (up, y * u::m) + along (work.facing, z * u::m));
      for (int i = 0; i < 64; ++i) {
        const auto phase = (t - .55f - .016f * i) / .31f;
        if (phase < 0.f || phase > 1.f)
          continue;
        const auto angle = i * 2.39f * u::rad;
        const auto aim =
          work.target +
          displacement (
            Vec3 (.36f * libm::cos (angle), 0, .29f * libm::sin (angle)));
        const auto fall = aim - nozzle.delta_from_zero ();
        const auto stream =
          displacement (x_of (fall), y_of (fall) * phase, z_of (fall));
        dl.push ();
        dl.translate (nozzle +
                      quantity_cast<isq::position_vector> (stream * phase));
        dl.scale (.78f, 2.3f, .78f);
        dl.sphere (.008f * u::m, 4, 3);
        dl.pop ();
      }
    } else {
      dl.material (.02f, .34f, .1f);
      dl.color (.9f, .118f, .039f);
      dl.translate (displacement (Vec3 (0, .041f, .015f)));
      const auto size =
        smoothstep (.48f, .64f, t) * (1.f - smoothstep (1.29f, 1.5f, t));
      dl.sphere (.049f * size * u::m, 12, 8);
      dl.pop ();
    }
    dl.plain ();
    dl.pop ();
  }

  void furnishings (render::DrawList& dl,
                    const GameLogicState& logic,
                    const RigaSites& sites,
                    plan_extent_t period,
                    std::span<const CompanionSnapshot> peers) {
    const auto eye = dl.origin ();
    const auto near = [&] (RigaFrame frame) {
      frame.at = terrain::nearest_image (frame.at, eye, period);
      return frame;
    };
    const auto& camp = logic.m_camp;
    const auto bed = [&] (RigaFrame posts, bool kalna) {
      if ((posts.at - eye).magnitude () > 125.f * u::m)
        return;
      const auto canvas = hammock (posts, kalna);
      // The actor already draws the loaded cloth and all its lines.
      if (camp.guest_bed && same_hammock_trees (*camp.guest_bed, canvas))
        return;
      for (const auto& peer : peers)
        if (peer.hung && same_hammock_trees (peer.hammock, canvas))
          return;
      draw_hammock (dl, canvas, {}, {});
    };
    if (camp.guest_bed && camp.hung &&
        (hammock_middle (camp.hammock) - eye).magnitude () < 185.f * u::m)
      draw_hammock (dl, camp.hammock, {}, {});
    const auto& play = logic.m_riga;
    if (sites.hola)
      hola::furnishings (dl, logic, *sites.hola, period);
    if (const auto& f = sites.fukusima) {
      bed (near (f->hammock), false);
      const auto room = near (f->sauna);
      if ((room.at - eye).magnitude () < 19.f * u::m)
        grate (dl,
               room,
               play.stove,
               seconds_between (logic.m_total_time, play.loaded));
      if (play.playing) {
        const auto bus = near (f->bus);
        if ((bus.at - eye).magnitude () < 66.f * u::m)
          equalizer (
            dl, bus, seconds_between (logic.m_total_time, play.downbeat));
      }
    }
    if (const auto& k = sites.kalna) {
      bed (near (k->hammock), true);
      for (std::size_t i = 0; i < play.beds.size (); ++i) {
        const auto gap =
          (near (i ? k->second_bed : k->beds).at - eye).magnitude ();
        if (gap < 38.f * u::m)
          tomatoes (dl,
                    near (tomato_bed (*k, i)),
                    play.beds[i],
                    logic.m_total_time,
                    gap < 15.f * u::m);
      }
    }
  }

  void illuminate (SceneLights& lights,
                   const FrameView& frame,
                   const GameLogicState& logic,
                   const RigaSites& sites,
                   plan_extent_t period) {
    const auto& play = logic.m_riga;
    const auto near = [&] (position_t p) {
      return terrain::nearest_image (p, frame.camera.position, period);
    };
    if (sites.hola) {
      for (std::size_t i = 0; i < play.baths.size (); ++i) {
        const auto& bath = play.baths[i].heater;
        const auto room = hola::tents[i].frame (sites.hola->plot);
        lights.add_fire (frame,
                         near (room.world (hola::stones)),
                         std::max (bath.flame, .33f * bath.embers),
                         .53f * scale_factor[one]);
      }
      hola::illuminate (lights, frame, logic, *sites.hola, period);
    }
    if (!sites.fukusima)
      return;
    const auto& f = *sites.fukusima;
    lights.add_fire (frame,
                     near (f.fire.world (hearth)),
                     pit_burn (play, logic.m_total_time),
                     1.3f * scale_factor[one]);
    const auto blaze = std::max (play.stove.flame, .33f * play.stove.embers);
    lights.add_fire (
      frame, near (f.sauna.world (firebox)), blaze, .53f * scale_factor[one]);
    if (play.playing &&
        (near (f.bus.at) - frame.camera.position).magnitude () < 52.f * u::m) {
      const auto elapsed = seconds_between (logic.m_total_time, play.downbeat);
      for (int side : { -1, 1 }) {
        const auto glow =
          loudspeaker (side, 1) + displacement (Vec3 (-.4f, 0, 0));
        lights.add ({ near (f.bus.world (glow)),
                      -f.bus.across (),
                      7.f * u::m,
                      side < 0 ? aqua : coral,
                      render::LocalLight::Shape::fire,
                      pulse (elapsed, side) * .81f,
                      {},
                      false });
      }
    }
  }

  void effects (render::Renderer& renderer,
                const FrameView& frame,
                const GameLogicState& logic,
                const RigaSites& sites,
                plan_extent_t period) {
    if (sites.hola) {
      const auto& baths = logic.m_riga.baths;
      for (unsigned i = 0; i < baths.size (); ++i) {
        if (baths[i].heater.steam <= .005f * proportion[one])
          continue;
        const auto room = hola::tents[i].frame (sites.hola->plot);
        const auto eye = frame.camera.position;
        draw_vapour (
          renderer,
          Vapour::steam,
          terrain::nearest_image (room.world (hola::stones), eye, period),
          eye,
          room.across (),
          frame.lighting.daylight,
          seconds_between (logic.m_total_time, baths[i].poured));
      }
      hola::effects (renderer, frame, logic, *sites.hola, period);
    }
    if (!sites.fukusima)
      return;
    const auto& f = *sites.fukusima;
    const auto& play = logic.m_riga;
    const auto fire = pit_burn (play, logic.m_total_time);
    const auto& stove = play.stove;
    const auto age = seconds_between (logic.m_total_time, play.poured);
    if (!stove.burning () && fire <= proportion_t {} && age > 5.f * u::s)
      return;
    const auto eye = frame.camera.position;
    const auto near = [&] (position_t p) {
      return terrain::nearest_image (p, eye, period);
    };
    const auto time = frame.environment.time;
    const auto wind = WildfireSystem::wind_direction (time);
    const auto day = frame.lighting.daylight;
    const auto pit = near (f.fire.world (hearth));
    if (fire > proportion_t {} && (pit - eye).magnitude () < 340.f * u::m) {
      draw_fire (renderer, pit, eye, fire, time, 1.4f * scale_factor[one]);
      draw_vapour (renderer, Vapour::smoke, pit, eye, wind, day, time, fire);
    }
    if (stove.burning ()) {
      const auto mouth =
        near (f.sauna.world (firebox + displacement (Vec3 (0, -.18f, .045f))));
      if ((mouth - eye).magnitude () < 66.f * u::m)
        draw_fire (
          renderer, mouth, eye, stove.flame, time, .46f * scale_factor[one]);
      const auto flue =
        f.sauna.world (displacement (Vec3 (6.914f, 4.398f, -3.407f)));
      draw_vapour (renderer,
                   Vapour::smoke,
                   near (flue),
                   eye,
                   wind,
                   day,
                   time,
                   stove.flame);
    }
    if (stove.steam > .005f * proportion[one])
      draw_vapour (renderer,
                   Vapour::steam,
                   near (f.sauna.world (stones)),
                   eye,
                   f.sauna.across (),
                   day,
                   age);
  }
}
