"""Synthetic sections and returns exercise the private site's importer."""
from types import SimpleNamespace
import unittest

import numpy as np
import shapely

from relief import terrain
from trees import lower_storeys


class Sections(unittest.TestCase):
    def setUp(self):
        self.band = dict(line=[[-3, 0], [3, 0]], offsets=[-2, 0, 2],
                         levels=[[15, 14, 13], [15, 14, 13]], fade=[1, 1])
        self.site = SimpleNamespace(h=13, config=dict(sections=[self.band]))
        self.x, self.z = np.meshgrid(np.arange(-4., 5.), np.arange(-4., 5.))
        self.base = np.full_like(self.x, .25)

    def apply(self):
        return terrain(self.site, self.x, self.z, self.base)

    def test_signed_offsets_and_absolute_levels(self):
        result = self.apply()
        np.testing.assert_allclose(result[3:6, 4], [1.5, 1, .5])
        mask = (abs(self.z) >= 2) | (abs(self.x) >= 3)
        np.testing.assert_array_equal(result[mask], self.base[mask])
        np.testing.assert_array_equal(self.base, .25)

    def test_north_south_strip_fades_at_both_ends(self):
        self.band.update(line=[[0, -3], [0, 3]], fade=[2, 1])
        result = self.apply()
        np.testing.assert_allclose(result[4, 3:6], [.5, 1, 1.5])
        np.testing.assert_allclose(result[[2, 6], 4], .625)

    def test_reject_seams_and_invalid_profiles(self):
        for key, value in [('offsets', [0, 0, 1]), ('levels', [[1, 2]]),
                           ('line', [[0, 0], [0, 0]]), ('fade', [0, 2]),
                           ('line', [[-5, 0], [3, 0]])]:
            old = self.band[key]
            self.band[key] = value
            with self.subTest(field=key), self.assertRaises(ValueError):
                self.apply()
            self.band[key] = old

    def test_old_survey_keeps_grid(self):
        self.site.config.clear()
        np.testing.assert_array_equal(self.apply(), self.base)


class Woodland(unittest.TestCase):
    def setUp(self):
        x, z = np.meshgrid(np.arange(-1.5, 1.51, .12),
                           np.arange(-1.5, 1.51, .12))
        self.hits = np.column_stack((x.ravel(), -z.ravel(), 3+x.ravel()*.4,
                                     np.full(x.size, 4.)))

    def fit(self, exclude=shapely.Polygon(), existing=()):
        def ground(x, z):
            return 1+x*.4
        return list(lower_storeys(self.hits, ground, [-4, -4, 4, 4],
                                  exclude, existing))

    def test_height_above_ground_exclusion_and_duplicates(self):
        trees = self.fit()
        self.assertEqual(len(trees), 1)
        self.assertAlmostEqual(trees[0][2], 2.)
        self.assertEqual(trees[0][6], 'brush')
        self.assertFalse(self.fit(shapely.box(-2, -2, 2, 2)))
        self.assertFalse(self.fit(existing=trees))
        self.assertTrue(self.fit(existing=[(0, 0, 19, 4, 4)]))

    def test_ground_and_single_echo_do_not_make_shrubs(self):
        self.hits[1:, 3] = 2.
        self.assertFalse(self.fit())
