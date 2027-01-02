#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/shared/play_season.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace moppe::game {
  // A fixed firing line and eight ground-anchored props. The camera gives
  // each shot a ray in the same periodic image as the visible targets.
  struct TargetRange {
    struct Point {
      points_t x {}, y {};
    };
    struct Shield {
      Point at;
      points_t radius;
    };
    struct Friend {
      Point at;
      points_t radius;
      std::uint64_t player;
    };
    std::vector<Friend> friends;
    std::vector<std::uint64_t> hits;
    bool tagged = false;
    bool scored_tag = false;
    std::vector<Shield> shields;
    bool protected_at (Point p) const {
      return std::ranges::any_of (shields, [p] (const Shield& s) {
        const auto dx = p.x - s.at.x;
        const auto dy = p.y - s.at.y;
        return dx * dx + dy * dy <= s.radius * s.radius;
      });
    }
    bool active = false;
    bool rocket = false;
    bool fired_rocket = false;
    bool flying = false;
    int score = 0, shots = 0, last = 0;
    seconds_t age = 2.f * u::s;
    static constexpr seconds_t flight = .32f * u::s;
    Point aim, impact;
    struct AimKeys {
      bool up = false, left = false, down = false, right = false;
    } keys;
    bool keyboard_aim = false;
    points_t width {}, height {};
    std::array<bool, 8> down {};
    std::array<bool, 8> broken {};

    // Three strokes from the clearing. Echo them or improvise; the last
    // two plates are always yours. A first shot can interrupt the call.
    struct Carillon {
      static constexpr seconds_t beat = .42f * u::s;
      static constexpr int calls[4][3] = {
        { 0, 2, 4 }, { 1, 4, 3 }, { 4, 2, 1 }, { 3, 0, 2 }
      };
      Season season = play_season ();
      std::array<int, 5> answer {};
      std::array<seconds_t, 5> since { beat, beat, beat, beat, beat };
      int count = 0, cursor = 0;
      seconds_t wait = beat;
      std::optional<std::array<std::uint8_t, 3>> friend_call;
      bool waiting = false;

      int note (int i) const {
        return friend_call ? (*friend_call)[i] - 1 : calls[int (season)][i];
      }

      bool echo () const {
        return count >= 3 && answer[0] == note (0) && answer[1] == note (1) &&
               answer[2] == note (2);
      }

      bool finished () const {
        return count == 5 && cursor == 6;
      }

      void tick (seconds_t dt) {
        if (waiting)
          return;
        if (!count && !cursor)
          season = play_season ();
        for (auto& t : since)
          t += dt;
        if ((count == 0 && cursor < 3) || (count == 5 && !finished ())) {
          wait -= dt;
          while (wait <= seconds_t {}) {
            if (count == 0) {
              since[note (cursor++)] = {};
              if (cursor == 3)
                break;
            } else if (cursor < 5) {
              since[answer[cursor++]] = {};
            } else {
              // Let the player's last note ring over a low fifth.
              since[0] = since[3] = {};
              if (echo ())
                since[2] = since[4] = {};
              ++cursor;
              break;
            }
            wait += cursor == 5 ? beat * 1.5f : beat;
          }
        }
      }
    } bells;

    void equip () {
      if (active)
        rocket = !rocket;
      else {
        keys = {};
        keyboard_aim = false;
        active = true;
        rocket = false;
      }
    }

    position_t line {};
    std::array<position_t, 8> props {};
    std::array<position_t, 8> visible {};
    std::array<bool, 8> clear {};
    position_t eye {};
    direction_t ahead {}, right {}, up {};
    points_t focal {};
    Point principal {};
    static constexpr meters_t board = .72f * u::m;
    static constexpr meters_t crate = .58f * u::m;
    static constexpr meters_t blast = 2.15f * u::m;
    std::array<bool, 8> pending {};
    int award = 0;
    bool near = false;

    void reset () {
      bells = {};
      down.fill (false);
      broken.fill (false);
      pending.fill (false);
      hits.clear ();
      scored_tag = flying = false;
      shots = score = last = 0;
      age = 2.f * u::s;
    }

    points_t radius () const {
      return std::min (width / 21.f, height / 13.f);
    }

    void aim_at_props () {
      pending.fill (false);
      award = 0;
      if (!near || focal <= points_t {})
        return;
      const auto ray =
        direction_value (ahead) +
        direction_value (right) * scalar_value ((aim.x - principal.x) / focal) +
        direction_value (up) * scalar_value ((principal.y - aim.y) / focal);
      int first = -1;
      meters_t closest = 150.f * u::m;
      for (int i = 0; i < int (props.size ()); ++i) {
        if (down[i] || !clear[i])
          continue;
        const auto delta = displacement_value (visible[i] - eye);
        meters_t t {}, miss {};
        if (i < 5) {
          // Timber stops cover the rear. Test the painted face itself.
          if (ray[2] <= .001f)
            continue;
          t = (delta[2] - .12f) / ray[2] * u::m;
          const auto offset = delta - ray * meters_value (t);
          miss = std::hypot (offset[0], offset[1]) * u::m;
          if (miss > board)
            continue;
        } else {
          // Intersect all six faces so a crate can be hit from the side.
          auto leave = closest;
          for (int axis = 0; axis < 3; ++axis) {
            const auto centre = delta[axis] * u::m;
            if (std::abs (ray[axis]) < .00001f) {
              if (abs (centre) > crate)
                leave = -1.f * u::m;
              continue;
            }
            const auto a = (centre - crate) / ray[axis];
            const auto b = (centre + crate) / ray[axis];
            t = std::max (t, std::min (a, b));
            leave = std::min (leave, std::max (a, b));
          }
          if (leave < t)
            continue;
        }
        if (t <= meters_t {} || t >= closest)
          continue;
        first = i;
        closest = t;
        award = miss <= board / 3.f ? 25 : 10;
      }
      if (first < 0 || (!rocket && first >= 5))
        return;
      pending[first] = true;
      if (rocket) {
        award = 0;
        for (int i = 0; i < int (props.size ()); ++i) {
          if (!down[i] &&
              length (displacement_value (props[i] - props[first])) * u::m <=
                blast) {
            pending[i] = true;
            award += 5;
          }
        }
      }
    }

    void resolve () {
      flying = false;
      broken = pending;
      last = award;
      for (int i = 0; i < int (down.size ()); ++i) {
        if (pending[i] && !down[i] && i < 5) {
          bells.since[i] = {};
          bells.answer[bells.count++] = i;
          bells.cursor = 0;
          bells.wait = Carillon::beat * 2.f;
        }
        down[i] |= pending[i];
      }
      for (const auto& peer : friends) {
        const auto dx = impact.x - peer.at.x;
        const auto dy = impact.y - peer.at.y;
        const auto reach =
          peer.radius + (fired_rocket ? radius () * 2.6f : points_t {});
        if (!protected_at (peer.at) && dx * dx + dy * dy <= reach * reach)
          hits.push_back (peer.player);
      }
      score += last;
    }

    bool fire () {
      if (!active || bells.waiting || protected_at (aim) ||
          width <= points_t {} || height <= points_t {} ||
          age < (fired_rocket ? .85f : .18f) * u::s)
        return false;
      scored_tag = false;
      aim_at_props ();
      ++shots;
      age = {};
      last = 0;
      impact = aim;
      broken.fill (false);
      flying = fired_rocket = rocket;
      if (!flying)
        resolve ();
      return true;
    }

    void tick (seconds_t dt) {
      if (active && near)
        bells.tick (dt);
      const int dx = keys.right - keys.left;
      const int dy = keys.down - keys.up;
      if (active && (dx || dy) && width > points_t {} && height > points_t {}) {
        keyboard_aim = true;
        const auto step = std::min (width, height) * seconds_value (dt) *
                          (dx && dy ? .70710678f : 1.f) * .5f;
        aim.x = std::clamp (aim.x + dx * step, points_t {}, width);
        aim.y = std::clamp (aim.y + dy * step, points_t {}, height);
      }
      age += dt;
      if (flying && age >= flight)
        resolve ();
    }
  };
}
