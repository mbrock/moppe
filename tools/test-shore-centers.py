#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy", "scipy", "scikit-image", "pyarrow"]
# ///
"""Tests with no game, network, GPU or world cache."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import numpy as np
from scipy import ndimage as ndi

from shore_centers.approach import Bank, shared_bank
from shore_centers.fields import (Shore, branches, partition, periodic_field,
                                  reach)
from shore_centers.journey import (Walk, check_cut, episodes, lattice, pacing,
                                   read_walk, sightlines, water_in_view)
from shore_centers.shelf import Shelf, keeps_neighbors, raise_bank
from shore_centers.survey import Survey, lake_window
from shore_centers.unfold import Trial, full_field, trials


class Fields(unittest.TestCase):
  def test_periodic_distance_and_footpoints_match_a_tiled_world(self):
    rng = np.random.default_rng(42)
    for shape in [(9, 15), (50, 81)]:
      mask = rng.random(shape) > 0.83
      mask[-1, -1] = True
      domain = np.pad(np.tile(mask, (3, 3)), 1)
      tiled = Shore(domain, 3.25)
      start = np.array([-3, -6])
      size = (10, 11)
      signed, foot = periodic_field(mask, 3.25, start, size)
      z, x = np.indices(size) + (start + shape + 1)[:, None, None]
      np.testing.assert_allclose(signed, tiled.signed[z, x])
      grid = np.moveaxis(np.indices(size), 0, -1) + start
      half = np.array(shape) / 2
      delta = (grid - foot + half) % shape - half
      np.testing.assert_allclose(np.linalg.norm(delta, axis=-1) * 3.25,
                                 np.abs(signed))

  def test_unseen_shore_beyond_initial_halo(self):
    woods = np.zeros((128, 128), bool)
    woods[-26, 0] = True
    signed, foot = periodic_field(woods, 1, (0, 0), (3, 3))
    self.assertEqual(signed[0, 0], -25.5)
    np.testing.assert_equal(foot[0, 0], [102.5, 0])
    with self.assertRaises(ValueError):
      periodic_field(~np.zeros_like(woods), 1, (0, 0), (3, 3))

  def test_medial_axis_shares_its_vote_between_banks(self):
    shore = Shore(np.pad(np.ones((1, 1), bool), 2), 1)
    center = next(branches(shore.wet))
    votes = shore.support(center, 0.01)
    np.testing.assert_equal(np.sort(votes), [0, 0, 0, 0, 1, 1, 1, 1])

  def test_shared_arc_wraps_but_never_skips_an_inlet(self):
    shore = Shore(np.pad(np.ones((3, 5), bool), 2), 1)
    values = np.zeros(len(shore.points))
    values[[0, -1, 1, 6]] = [1, 0.8, 0.6, 0.9]
    trial = Trial(0, shore, None, None, 2, values, "")
    np.testing.assert_equal(np.array(list(shared_bank(trial))),
                            shore.points[[0, -1, 1]])

  def test_projection_is_exact_for_pixel_squares(self):
    lake = np.zeros((9, 12), bool)
    lake[2:7, 3:10] = True
    shore = Shore(lake, 2)
    self.assertEqual(shore.signed[2, 4], 1)
    self.assertEqual(shore.signed[1, 4], -1)
    self.assertAlmostEqual(shore.signed[1, 2], -np.sqrt(2))
    self.assertEqual(shore.signed[4, 5], 5)
    delta = np.indices(lake.shape).transpose(1, 2, 0) - shore.points[shore.nearest]
    np.testing.assert_allclose(np.linalg.norm(delta, axis=-1) * 2,
                               np.abs(shore.signed))

  def test_maximin_matches_every_threshold_including_ties(self):
    d = np.array([[8, 1, 7, 5], [6, 4, 4, 5], [0, 0, 0, 0], [1, 7, 0, 1]])
    marker = np.zeros_like(d, bool)
    marker[0, 0] = True
    result = reach(d, marker)
    self.assertEqual(result[0, 2], 4)
    for k in range(1, 9):
      np.testing.assert_array_equal(result >= k,
                                    ndi.binary_propagation(marker, mask=d >= k))

  def test_local_merge_is_not_escape_to_open_water(self):
    d = np.array([[9, 2, 8, 4, 6]], dtype=float)
    items = list(branches(d))
    self.assertEqual([(c.radius, c.escape) for c in items],
                     [(9, 0), (8, 2), (6, 4)])
    self.assertEqual(reach(d, d == 6)[0, 0], 2)
    np.testing.assert_equal(sum(full_field(d.shape, c) for c in items), d)

  def test_partition_both_signs_including_the_mainland(self):
    rng = np.random.default_rng(126)
    for _ in range(5):
      shore = Shore(np.pad(rng.random((18, 30)) > 0.4, 2), 1.75)
      for d, base in [(shore.wet, np.zeros_like(shore.wet)),
                      (shore.dry, shore.land_base)]:
        total = base.copy()
        for c in branches(d, base):
          self.assertAlmostEqual(c.field.max(), c.strength)
          total[c.box] += c.field
        np.testing.assert_allclose(total, d)

  def test_each_component_is_recoverable_from_the_compact_tree(self):
    rng = np.random.default_rng(42)
    shore = Shore(np.pad(rng.random((28, 17)) > 0.4, 3), 2.75)
    tree = partition(shore)
    parts = np.zeros((len(tree.parent), *shore.water.shape))
    for p in np.ndindex(shore.water.shape):
      self.assertEqual(tree.wet[tree.label[p]], shore.water[p])
      for i, value in tree.contributions(p, abs(shore.signed[p])):
        self.assertGreater(value, 0)
        parts[i][p] = value
    expected = [*branches(shore.wet), *branches(shore.dry, shore.land_base)]
    self.assertEqual(len(expected) + 2, len(parts))
    np.testing.assert_allclose(parts[1], shore.land_base)
    for i, c in enumerate(expected, 2):
      np.testing.assert_equal(tree.peak[i], c.peak)
      np.testing.assert_allclose(parts[i], full_field(shore.water.shape, c))
    np.testing.assert_allclose(parts.sum(axis=0), abs(shore.signed))

  def test_lake_straddling_both_seams(self):
    lake = np.zeros((40, 40), bool)
    lake[14:24, 16:22] = True
    a, _ = lake_window(lake, (19, 19), padding=3)
    b, start = lake_window(np.roll(lake, (21, 21), axis=(0, 1)),
                           (0, 0), padding=3)
    np.testing.assert_equal(a, b)
    np.testing.assert_equal(start, [-8, -6])
    with self.assertRaises(ValueError):
      lake_window(np.ones_like(lake), (0, 0))

  def test_island_cannot_be_a_headland(self):
    water = np.zeros((50, 60), bool)
    water[5:-5, 5:-5] = True
    water[20:30, 20:30] = False
    s = Shore(water, 1)
    self.assertTrue(any(c.escape == 0 for c in branches(s.dry, s.land_base)))
    self.assertFalse(list(s.pairs(1, 2)))

  def test_a_secondary_peak_on_an_island_still_has_no_dry_exit(self):
    z, x = np.indices((80, 120))
    water = (z > 6) & (z < 74) & (x > 6) & (x < 114)
    island = ((np.hypot(z - 40, x - 40) <= 16) |
              (np.hypot(z - 40, x - 77) <= 12) |
              ((abs(z - 40) < 4) & (x > 40) & (x < 77)))
    shore = Shore(water & ~island, 1)
    land = list(branches(shore.dry, shore.land_base, 1))
    self.assertTrue(any(c.escape and not shore.land_base[c.peak] for c in land))
    self.assertTrue(any(c.escape for c in branches(shore.wet, minimum=1)))
    self.assertFalse(list(shore.pairs(1, 4)))

  def test_strength_can_increase_as_the_passage_fails(self):
    row, col = np.indices((120, 160))
    water = ((np.hypot(row - 50, col - 45) <= 35) |
             (np.hypot(row - 50, col - 109) <= 27) |
             ((row >= 32) & (row <= 80) & (col > 44) & (col < 110)))
    water &= ~((np.hypot(row - 56, col - 82) <= 13) |
               ((row >= 56) & (abs(col - 82) < 6)))
    original = water.copy()
    shore = Shore(water, 1)
    c, h, _, _ = max(shore.pairs(1, 4), key=lambda pair: pair[3])
    cases = list(trials(shore, c, h, 4, 2, np.arange(0, 18)))
    self.assertIsNotNone(cases[0].landing)
    self.assertTrue(any(t.cove.strength > c.strength and
                        t.cape.strength > h.strength and not t.reason
                        for t in cases))
    self.assertEqual(cases[-1].passage, 0)
    self.assertIsNone(cases[-1].landing)
    np.testing.assert_equal(water, original)

  def test_a_neighbor_cannot_be_erased_or_absorbed(self):
    a = np.array([[5., 8., 4., 0., 6., 8., 6.]])
    two = list(branches(a))
    one = list(branches(np.maximum(5., a)))
    shallow = list(branches(a * .6))
    self.assertTrue(keeps_neighbors(two, two, a.shape, 1))
    self.assertFalse(keeps_neighbors(two, [], a.shape, 1))
    self.assertFalse(keeps_neighbors(two, one[:1], a.shape, 1))
    self.assertFalse(keeps_neighbors(two, shallow, a.shape, 1))


class Approach(unittest.TestCase):
  def setUp(self):
    # A glade between two stands on the near side of a lake. The
    # supplied trail field on the far bank cannot cross the lake.
    survey = self.survey = Survey.__new__(Survey)
    survey.origin = np.zeros(2, dtype=int)
    survey.shape = (300, 300)
    survey.cell = 10
    z, x = np.indices(survey.shape)
    water = (x > 145) & (x < 211) & (abs(z - 150) < 70)
    survey.water = np.where(water, 50., 0.)
    survey.height = np.where(water, 49., 51.)
    self.trail = (x == 112).astype(float)
    trees = ((abs(z - 150) > 5) & (x > 90) & (x < 145)).astype(float)
    survey.read = lambda *args: (trees, self.trail)
    shore = Shore(water, survey.cell)
    support = np.zeros(len(shore.points))
    support[np.all(shore.points == [150, 145.5], axis=1)] = 1
    self.trial = Trial(0, shore, next(branches(shore.wet)), None, 20,
                       support, "")

  def test_route_starts_at_a_trail_and_yields_to_the_bench(self):
    bank = Bank(self.survey, self.trial)
    plan = bank.approach(self.trial)
    self.assertEqual(plan.path[0, 1], 112)
    self.assertTrue(np.all(plan.path[:, 1] < 145.5))
    self.assertGreater(np.linalg.norm(plan.path - plan.bench, axis=1).min()
                       * self.survey.cell, 2)
    self.assertGreater(np.dot(plan.facing, plan.landing - plan.bench), 0)
    self.trial.extension = 2
    with self.assertRaisesRegex(ValueError, "unedited"):
      bank.approach(self.trial)

  def test_inaccessible_trail_cannot_summon_a_path(self):
    self.trail[:] = 0
    self.trail[150, 215] = 1
    self.survey.height[:81, :] = self.survey.height[219:, :] = 40
    bank = Bank(self.survey, self.trial)
    with self.assertRaisesRegex(ValueError, "reachable"):
      bank.approach(self.trial)

  def test_glade_and_cove_reach_the_game_in_world_coordinates(self):
    self.survey.seed = 7
    trees, _ = self.survey.read()
    z, x = np.indices(trees.shape)
    # Pinch the gap between the stands, making a real open branch.
    trees[(x <= 127) & (x > 112) & (abs(z - 150) > 1)] = 1
    bank = Bank(self.survey, self.trial)
    plan = bank.approach(self.trial)
    self.assertIsNotNone(plan.glade)
    with TemporaryDirectory() as folder:
      path = Path(folder) / "shore.plan"
      self.survey.write_plan(plan, path)
      line = path.read_text().splitlines()[-1].split()
    self.assertEqual(line[0], "glade")
    np.testing.assert_allclose(np.array(line[1:], float),
                               [1330, 1500, plan.glade.radius, 1780, 1130])

  def test_a_trail_already_at_the_seat_can_continue_to_the_water(self):
    self.trail[:, 144] = 1
    bank = Bank(self.survey, self.trial)
    plan = bank.approach(self.trial)
    self.assertEqual(len(plan.path), 2)
    self.assertEqual(plan.path[0, 1], 144.)
    self.assertGreater(plan.path[1, 1], 145.)
    with self.assertRaisesRegex(ValueError, "direction"):
      bank.fit(self.trial.cove, plan.path[0], plan.path[:1], None)

  def test_a_ridge_can_hide_the_view_from_a_dry_seat(self):
    bank = Bank(self.survey, self.trial)
    shoreward = np.array([0., 1.])
    seat = np.array([150., 140.])
    gaze = bank.outlook(self.trial.cove, seat, shoreward)
    self.assertGreater(gaze @ shoreward, .999)
    bank.h[:, 143 - bank.start[1]] = 65.
    with self.assertRaisesRegex(ValueError, "see the cove"):
      bank.outlook(self.trial.cove, seat, shoreward)

  def test_fill_follows_the_bed_without_cutting_the_hill(self):
    points = np.column_stack((np.zeros(5), [0, 1, 2, 6, 10]))
    high = np.array([52., 49., 49., 49., 49.])
    shelf = Shelf(np.zeros(2), 2)
    bed = raise_bank(high, points, 1., 50., [shelf])
    np.testing.assert_allclose(bed, [52, 50.36, 50.36, 49.68, 49])
    np.testing.assert_equal(high, [52, 49, 49, 49, 49])

  def test_deck_moves_with_the_bank_between_lattice_points(self):
    bank = Bank(self.survey, self.trial)
    before = bank.approach(self.trial)
    # A shelf half a cell in radius, centred just offshore.
    pad = Shelf(np.array([150., 146.]), 5)
    bank.bed = lambda p: raise_bank(bank.sample(p), p, self.survey.cell,
                                   bank.level, [pad])
    after = bank.approach(self.trial)
    self.assertGreater(np.linalg.norm(after.path[-1] - before.path[-1]), 1)
    height = bank.bed(after.path[-1:])
    self.assertGreaterEqual(height[0], bank.level + 0.18)
    self.assertLess(height[0], bank.level + 0.25)


class Journey(unittest.TestCase):
  def test_a_held_photo_consumes_one_source_frame(self):
    cut = [[0, 0, 11, "move"], [11, 61, 14, "still"], [25, 62, 28, "move"]]
    self.assertEqual(check_cut(cut, 2.76), cut)
    with self.assertRaises(ValueError):
      check_cut(cut, 3.75)

  def test_reject_broken_clocks_and_missing_footage(self):
    for bad in ([9, 15, 15, "move"], [10, 9, 21, "move"],
                [10, 16, 0, "still"], [10, 15, 15, "other"],
                [10, 15, 15.1, "move"], [10, 15], None):
      with self.subTest(bad=bad), self.assertRaises(ValueError):
        check_cut([[0, 0, 10, "move"], bad], 1)
    for bad in ([], None, [[0, 1, 29, "move"]]):
      with self.assertRaises(ValueError):
        check_cut(bad, 1)

  def test_a_window_centered_across_a_seam(self):
    p = np.array([[14., 6.], [2., 6.], [8., 7.]])
    q = lattice(p, np.array([16., 16.]), np.array([13, 5]), 1, (4, 13))
    np.testing.assert_array_equal(q, [[1, 1], [5, 1], [11, 2]])

  def test_sight_targets_are_weighted_by_cove_mass(self):
    class Basin:
      cell = 1.
      shape = (16, 16)
      height = np.zeros(shape)
      water = np.ones(shape)

      def read(self, table, column):
        return (np.zeros(self.shape),)

    eye = np.array([[0., 2., 5.]])
    walk = Walk(np.zeros(1), eye, eye, np.array([[1., 0, 0]]),
                np.zeros(1, bool), None)
    cove = np.zeros((3, 10))
    with self.assertRaisesRegex(ValueError, "no support"):
      water_in_view(Basin(), walk, cove, np.array([-4, 4]))
    cove[1, 0] = 3  # Behind the camera.
    cove[1, 8] = 1
    score = water_in_view(Basin(), walk, cove, np.array([-4, 4]))
    np.testing.assert_allclose(score, [.25])

  def test_a_low_saddle_splits_one_walk_into_two_centers(self):
    time = np.arange(6.)
    ridge = np.array([0., 4, 3, 5, 2, 0])
    events = episodes(time, ridge, .5)
    self.assertEqual([(e["time"], e["strength"]) for e in events],
                     [(3, 5), (1, 1)])
    self.assertEqual(len(episodes(time, ridge, 2)), 1)
    self.assertFalse(episodes(time, -ridge, .5))

  def test_hills_screen_the_cove_even_at_the_world_seam(self):
    # The walker looks east across x=16 to a patch of open water.
    bed = np.zeros((16, 16))
    trees = np.zeros_like(bed)
    eye = np.array([[14., 3., 6.], [14., 3., 6.]])
    look = np.array([[1., 0, 0], [-1., 0, 0]])
    targets = np.array([[4., 6.], [5., 6.]])

    def scores():
      return sightlines(bed, trees, 1., 1., eye, look, targets,
                        np.array([.75, .25]))

    np.testing.assert_allclose(scores(), [1., 0.])
    bed[:, :2] = 1.1
    trees[:, :2] = 1
    self.assertTrue(0 < scores()[0] < 1)
    bed[:, 0] = 5
    np.testing.assert_allclose(scores(), [0., 0.])

  def test_a_detour_to_an_actual_tree_keeps_its_own_time(self):
    t = np.arange(90.) / 2
    feet = np.stack((t, t * 0, t * 0), axis=1)
    walk = Walk(t, feet, feet, feet, t >= 43, np.array([118., 0, 0]))
    woods = np.maximum(0, 24 - 3 * np.abs(t - 19))
    events, hold = pacing(walk, woods, t * 0, 10, np.array([100., 100.]))
    self.assertEqual([(e["kind"], e["time"]) for e in events],
                     [("fork", 0), ("tree", 18), ("seat", 43)])
    self.assertTrue(np.all(hold[(t >= 16) & (t <= 20)] == 1))
    self.assertTrue(np.all(hold[t >= 43] == 1))
    self.assertEqual(hold[t == 32], 0)
    # No tree was built, so let the stand determine the moment.
    walk.pine = None
    events, _ = pacing(walk, woods, t * 0, 10, np.array([100., 100.]))
    self.assertEqual(events[1]["kind"], "wood")

  def test_a_trace_must_reach_the_seat_in_one_take(self):
    text = "moppe: world: seed=17 play\n"
    text += "".join(f"moppe: shore trace {t} 1 2 3 1 3 3 0 0 1 0\n"
                    for t in (0, .25, .5))
    with self.assertRaisesRegex(ValueError, "sits down"):
      read_walk(text, 17)
    text += "moppe: shore trace .75 1 2 3 1 3 3 0 0 1 1\n"
    self.assertAlmostEqual(read_walk(text, 17).time[-1], .75)
    for wrong, seed in [(text * 2, 17), (text, 18),
                        (text.replace(".75", "nan"), 17)]:
      with self.assertRaises(ValueError):
        read_walk(wrong, seed)

  def test_the_final_panorama_does_not_hide_an_earlier_glimpse(self):
    t = np.arange(60.) / 2
    p = np.zeros((len(t), 3))
    walk = Walk(t, p, p, p, t >= 25, None)
    view = np.where(t >= 25, 1., np.where((t >= 9) & (t < 12), .2, 0.))
    events, _ = pacing(walk, t * 0, view, 1, np.array([16, 16]))
    self.assertEqual([(e["kind"], e["time"]) for e in events],
                     [("fork", 0), ("cove", 9), ("seat", 25)])


if __name__ == "__main__":
  unittest.main()
