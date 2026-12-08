#include <moppe/game/hud.hh>
#include <tests/test.hh>

#include <algorithm>
#include <vector>

using namespace moppe;

namespace {
  template <typename A, typename B>
  concept addable = requires (A a, B b) { a + b; };
}

// Points on the screen, pixels in a raster, and metres in the world are
// three dimensions: none adds to another, and the host's pointer readings
// are the HUD's points.
static_assert (!addable<points_t, pixels_t>);
static_assert (!addable<points_t, meters_t>);
static_assert (!addable<pixels_t, meters_t>);
static_assert (addable<points_t, decltype (display_points (1.0f))>);

namespace {
  using Mark = game::HudState::Waymark;

  Mark at (std::uint64_t who, float x, float y, bool in_view = true) {
    Mark mark;
    mark.who = who;
    mark.x = x * u::pt;
    mark.y = y * u::pt;
    mark.in_view = in_view;
    mark.alpha = 1.0f * opacity[one];
    return mark;
  }

  // A marker stands over its members' middle, 40 points square alone
  // and 30 wider for each further member, as a group's block widens
  // with what it lists.
  std::vector<unsigned> grouped (const std::vector<Mark>& marks,
                                 std::vector<std::uint64_t> before = {}) {
    auto groups = game::group_waymarks (
      marks,
      [&] (unsigned group) {
        points_t x = 0.0f * u::pt, y = 0.0f * u::pt;
        int n = 0;
        for (unsigned i = 0; i < marks.size (); ++i)
          if (group & (1u << i)) {
            x += marks[i].x;
            y += marks[i].y;
            ++n;
          }
        x /= static_cast<float> (n);
        y /= static_cast<float> (n);
        const points_t half = (20.0f + 15.0f * (n - 1)) * u::pt;
        const points_t tall = 20.0f * u::pt;
        return game::HudBox { x - half, y - tall, x + half, y + tall };
      },
      before);
    std::ranges::sort (groups);
    return groups;
  }
}

MOPPE_TEST (waymarks_whose_markers_would_meet_share_one) {
  // Boxes 40 wide: centres 45 apart leave a 5-point gap, which joins;
  // 47 apart leave 7, which does not.
  MOPPE_CHECK (
    grouped ({ at (Mark::Bike, 100, 100), at (Mark::Jeep, 145, 100) }) ==
    std::vector<unsigned> { 3 });
  MOPPE_CHECK (
    grouped ({ at (Mark::Bike, 100, 100), at (Mark::Jeep, 147, 100) }) ==
    (std::vector<unsigned> { 1, 2 }));
  // The other player and a place join machines just as machines do.
  MOPPE_CHECK (grouped ({ at (Mark::Companion, 100, 100),
                          at (Mark::Place, 100, 120),
                          at (Mark::Boat, 500, 100) }) ==
               (std::vector<unsigned> { 3, 4 }));
  // A mark in view and one pinned to the edge point different ways, and
  // a faded-out mark is not drawn at all.
  MOPPE_CHECK (
    grouped ({ at (Mark::Bike, 100, 100), at (Mark::Jeep, 100, 100, false) }) ==
    (std::vector<unsigned> { 1, 2 }));
  auto faded = at (Mark::Jeep, 100, 100);
  faded.alpha = 0.0f * opacity[one];
  MOPPE_CHECK (grouped ({ at (Mark::Bike, 100, 100), faded }) ==
               std::vector<unsigned> { 1 });
}

MOPPE_TEST (waymark_groups_grow_until_no_two_markers_meet) {
  // The third's marker keeps 20 points clear of either of the first
  // two's alone, but the wider marker of the pair they make reaches it.
  MOPPE_CHECK (grouped ({ at (Mark::Bike, 0, 0),
                          at (Mark::Jeep, 0, 30),
                          at (Mark::Tractor, 60, 15),
                          at (Mark::Caddy, 400, 0) }) ==
               (std::vector<unsigned> { 7, 8 }));
}

MOPPE_TEST (waymark_groups_part_only_past_a_wider_gap) {
  // 20 points apart: alone they stay apart, but a group they formed
  // last frame holds; at 31 it lets go.
  const std::vector<Mark> close { at (Mark::Bike, 0, 0),
                                  at (Mark::Jeep, 60, 0) };
  MOPPE_CHECK (grouped (close) == (std::vector<unsigned> { 1, 2 }));
  MOPPE_CHECK (grouped (close, { Mark::Bike | Mark::Jeep | Mark::Boat }) ==
               std::vector<unsigned> { 3 });
  MOPPE_CHECK (grouped ({ at (Mark::Bike, 0, 0), at (Mark::Jeep, 71, 0) },
                        { Mark::Bike | Mark::Jeep }) ==
               (std::vector<unsigned> { 1, 2 }));
  // Being together with someone else does not count.
  MOPPE_CHECK (grouped (close, { Mark::Bike | Mark::Boat }) ==
               (std::vector<unsigned> { 1, 2 }));
}
