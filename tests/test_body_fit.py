"""Observable silhouette area and centimetre widths in the body-fit report."""
import unittest

import numpy as np

from scripts.body_fit import band_width, iou


class BodyFitTests(unittest.TestCase):
    def test_iou_counts_both_kinds_of_miss_only_on_visible_pixels(self):
        model = np.array([[1, 1, 0, 0], [1, 0, 1, 0]], bool)
        ref = np.array([[1, 0, 1, 1], [1, 1, 0, 0]], bool)
        valid = np.array([[1, 1, 1, 1], [0, 0, 0, 1]], bool)
        self.assertEqual(iou(model, ref, valid), .25)
        self.assertIsNone(iou(model, ref, np.zeros_like(valid)))

    def test_band_averages_visible_leg_widths_in_cm(self):
        model = np.zeros((4, 16), bool)
        model[1:3, 2:6] = model[1:3, 9:13] = True
        ref = model.copy()
        ref[1, 2:4] = ref[2, 9] = False
        valid = np.ones_like(model)
        valid[1, 2] = False  # One missing reference pixel is behind hair.
        model[0] = model[3] = model[:, 15] = True  # Neighbouring bands and A-pose arm.
        rows = np.array([False, True, True, False])
        cols = np.arange(16) < 14
        measured = band_width(model, ref, valid, rows, cols, cm_px=.4, limbs=2)
        self.assertAlmostEqual(measured['model_cm'], (7 + 8) / 2 * .4 / 2)
        self.assertAlmostEqual(measured['reference_cm'], (6 + 7) / 2 * .4 / 2)
        self.assertAlmostEqual(measured['error_cm'], .2)
        self.assertAlmostEqual(measured['full_model_cm'], 8 * .4 / 2)


if __name__ == '__main__':
    unittest.main()
