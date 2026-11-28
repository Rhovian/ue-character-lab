"""Reference-plane projection and the independent eye-midline comparison."""
import unittest

import numpy as np

from scripts.head_fit import midline_shift, projection


class HeadFitTests(unittest.TestCase):
    def test_plate_projection_uses_camera_axis_and_native_origin(self):
        shape = (100, 80)
        plate = (.2, 1.5, 164.)
        point = (2.5, -.5, 166.)
        np.testing.assert_allclose(projection(point,shape,plate), (45,40))
        np.testing.assert_allclose(projection(point,shape,plate,side=True), (30,40))

    def test_midline_registration_preserves_signed_original_offset(self):
        shape = (100,80)
        plate = (.2,1.,164.)
        model_axis = projection((0,-9.,165.),shape,plate)
        shift = midline_shift(shape,plate,31)
        np.testing.assert_allclose(model_axis, (35,45))
        self.assertEqual(shift,-4)
        np.testing.assert_allclose(model_axis + (shift,0), (31,45))


if __name__ == '__main__':
    unittest.main()
