"""Reference-plate framing for the shaded sheet, and the locality of the facial relief pass."""
import unittest

import numpy as np

from scripts.head_cage import relief
from scripts.head_sheet import crop_box

FRAME = {'half_cm': 10., 'bottom_cm': 150., 'top_cm': 170., 'centre_cm': [0., -4.], 'render_size': [100, 100]}
FRONT = {'scale_cm_px': .5, 'size_px': [400, 600], 'centre_cm': 2., 'height_cm': 160., 'profile': False}


class PlateFramingTests(unittest.TestCase):
    def test_frontal_box_is_taken_about_the_plate_midline(self):
        # The plate's own midline offset shifts the window, so both images show the same anatomy.
        self.assertEqual(crop_box(FRONT, FRAME), (176., 280., 216., 320.))

    def test_profile_box_uses_the_depth_centre_not_the_midline(self):
        box = crop_box({**FRONT, 'profile': True, 'centre_cm': 0.}, FRAME)
        self.assertEqual((box[0], box[2]), (172., 212.))
        self.assertEqual((box[1], box[3]), (280., 320.))


class FacialReliefTests(unittest.TestCase):
    def sample(self, x, z, y=-13.):
        return float(relief(np.array([x]), np.array([y]), np.array([z]))[0])

    def test_relief_is_mirror_symmetric_and_confined_to_the_face(self):
        self.assertAlmostEqual(self.sample(3.4, 167.2), self.sample(-3.4, 167.2))
        self.assertEqual(self.sample(3.4, 167.2, y=2.), 0.)  # Back of the skull at brow height.
        self.assertLess(abs(self.sample(3.4, 174.)), 1e-4)  # Cranial vault, above every band.

    def test_brow_comes_forward_and_the_palpebral_sulcus_goes_back(self):
        self.assertGreater(self.sample(3.4, 167.3), .2)
        self.assertLess(self.sample(3.25, 166.45), -.1)

    def test_mental_pad_comes_forward_over_a_recessed_sulcus(self):
        self.assertGreater(self.sample(0., 155.0), .2)
        self.assertLess(self.sample(0., 156.5), 0.)


if __name__ == '__main__':
    unittest.main()
