"""Tests for the pieces of the Quinn-to-her rig transfer that do not need Blender.

The wrap itself is Blender's shrinkwrap, so what is tested here is what I wrote around it: how
a bone follows the wrap field, and where the midline bones end up.
"""
import sys
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from scripts import rig_transfer as tr


class Head:
    """Stands in for a bone head; the real one is a mathutils Vector in a metre armature."""

    def __init__(self, position):
        self.position = np.asarray(position, dtype=float) / 100

    def __rmatmul__(self, other):
        return self.position


class Identity:
    def __matmul__(self, other):
        return other if not hasattr(other, 'position') else other.position


class Bone:
    def __init__(self, name, head):
        self.name, self.head_local = name, Head(head)


class Armature:
    """Only the two attributes carry_joints reads."""

    def __init__(self, bones):
        self.matrix_world = Identity()
        self.data = type('Data', (), {'bones': bones})()


class CarryTests(unittest.TestCase):
    def setUp(self):
        self.surface = np.array([[x, y, z] for x in (-6.0, 0.0, 6.0) for y in (-6.0, 0.0, 6.0)
                                 for z in (94.0, 100.0, 106.0)])

    def test_uniform_field_carries_the_joint_with_it(self):
        armature = Armature([Bone('pelvis', (0.0, 0.0, 100.0))])
        shifted = self.surface + np.array([0.0, 0.0, 3.0])
        joints, report = tr.carry_joints(armature, self.surface, shifted, neighbours=27)
        np.testing.assert_allclose(joints['pelvis'], [0.0, 0.0, 103.0], atol=1e-6)
        self.assertAlmostEqual(report['pelvis'], 3.0, places=3)

    def test_a_joint_ignores_a_bulge_on_the_far_side_of_the_body(self):
        armature = Armature([Bone('pelvis', (0.0, 0.0, 100.0))])
        shifted = self.surface.copy()
        far = shifted[:, 0] > 5.0
        shifted[far] += np.array([4.0, 0.0, 0.0])
        _, report = tr.carry_joints(armature, self.surface, shifted, neighbours=27, spread=2.0)
        # A joint 6 cm from the only vertices that moved follows 4 cm of bulge by 0.043 cm:
        # this is what stopped twelve-nearest from throwing the pelvis 2.9 cm off centre.
        self.assertLess(report['pelvis'], 0.1)

    def test_nearer_surface_counts_for_more_than_farther_surface(self):
        armature = Armature([Bone('upperarm_l', (6.0, 0.0, 100.0))])
        shifted = self.surface.copy()
        shifted[shifted[:, 0] > 5.0] += np.array([0.0, 0.0, 2.0])
        joints, _ = tr.carry_joints(armature, self.surface, shifted, neighbours=27, spread=3.0)
        self.assertGreater(joints['upperarm_l'][2], 101.0)
        self.assertLess(joints['upperarm_l'][2], 102.0)

    def test_the_field_is_read_in_centimetres(self):
        armature = Armature([Bone('head', (0.0, 0.0, 100.0))])
        joints, _ = tr.carry_joints(armature, self.surface, self.surface, neighbours=9)
        np.testing.assert_allclose(joints['head'], [0.0, 0.0, 100.0], atol=1e-9)


class MidlineTests(unittest.TestCase):
    def test_an_unpaired_deform_bone_is_put_back_on_the_midline(self):
        joints = {'pelvis': np.array([0.555, -2.0, 96.0])}
        moved = tr.flatten_midline(joints)
        self.assertEqual(moved, {'pelvis': 0.555})
        self.assertEqual(joints['pelvis'][0], 0.0)
        np.testing.assert_allclose(joints['pelvis'][1:], [-2.0, 96.0])

    def test_paired_bones_are_left_to_the_mirror_pass(self):
        joints = {'upperarm_l': np.array([16.0, 2.0, 137.0]),
                  'upperarm_r': np.array([-15.4, 2.1, 137.2])}
        self.assertEqual(tr.flatten_midline(joints), {})
        self.assertEqual(joints['upperarm_l'][0], 16.0)

    def test_ik_hand_gun_keeps_its_offset(self):
        joints = {'ik_hand_gun': np.array([-50.0, 0.0, 100.0]),
                  'ik_foot_root': np.array([0.0, 0.0, 0.0])}
        self.assertEqual(tr.flatten_midline(joints), {})
        self.assertEqual(joints['ik_hand_gun'][0], -50.0)

    def test_a_bone_already_centred_is_not_reported_as_moved(self):
        joints = {'spine_03': np.array([0.0, -4.2, 108.9])}
        self.assertEqual(tr.flatten_midline(joints), {})


class AimChainTests(unittest.TestCase):
    def test_no_bone_is_aimed_before_the_bone_that_carries_it(self):
        # Aiming a bone carries its descendants with it, so an ancestor aimed after its
        # descendant would undo the descendant's aim. A bone appearing first as a child and
        # then as a parent is the correct order; a child that was already a parent is not.
        aimed = set()
        for parent, child in tr.aim_pairs():
            self.assertNotIn(child, aimed, f'{child} is carried by a bone aimed after it')
            aimed.add(parent)

    def test_both_sides_are_covered_and_the_midline_is_not_duplicated(self):
        pairs = list(tr.aim_pairs())
        self.assertIn(('clavicle_l', 'upperarm_l'), pairs)
        self.assertIn(('clavicle_r', 'upperarm_r'), pairs)
        self.assertEqual(sum(1 for pair in pairs if pair == ('spine_04', 'spine_05')), 1)

    def test_each_finger_segment_is_aimed_from_the_metacarpal_outwards(self):
        pairs = list(tr.aim_pairs())
        self.assertIn(('lowerarm_l', 'hand_l'), pairs)
        for finger in ('index', 'middle', 'ring', 'pinky'):
            self.assertIn((f'{finger}_metacarpal_l', f'{finger}_01_l'), pairs)
            self.assertIn((f'{finger}_01_l', f'{finger}_02_l'), pairs)
            self.assertIn((f'{finger}_02_r', f'{finger}_03_r'), pairs)
        self.assertIn(('thumb_01_l', 'thumb_02_l'), pairs)
        self.assertIn(('thumb_02_l', 'thumb_03_l'), pairs)
        # The thumb has no metacarpal of its own on this skeleton.
        self.assertNotIn('thumb_metacarpal_l', {parent for parent, _ in pairs})

    def test_a_bone_the_operator_has_not_placed_keeps_the_fitted_position(self):
        joints = {'index_01_l': np.array([53.9, -0.7, 104.4]),
                  'index_metacarpal_l': np.array([50.0, -0.7, 107.0])}
        fitted = {'index_01_l': np.array([55.3, -0.7, 102.6]),
                  'index_metacarpal_l': np.array([49.0, -0.7, 106.0])}
        kept = tr.keep_fitted_hands(joints, fitted, bones=tuple(joints),
                                    placed={'index_01_l'})
        self.assertEqual(list(kept), ['index_metacarpal_l'])
        np.testing.assert_allclose(joints['index_01_l'], [53.9, -0.7, 104.4])
        np.testing.assert_allclose(joints['index_metacarpal_l'], [49.0, -0.7, 106.0])


class TargetFileTests(unittest.TestCase):
    def test_the_operator_file_is_read_as_centimetres(self):
        import json
        import tempfile
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'joint-overrides.json'
            path.write_text(json.dumps({'overrides': {
                'upperarm_l': {'before_m': [0.1595, 0.0203, 1.3744],
                               'after_m': [0.1193, 0.0203, 1.4002]}}}))
            targets = tr.operator_targets(path)
            np.testing.assert_allclose(targets['upperarm_l'], [11.93, 2.03, 140.02], atol=1e-9)

    def test_a_missing_file_leaves_the_landmark_aim_in_charge(self):
        self.assertEqual(tr.operator_targets(Path('/does/not/exist.json')), {})
        self.assertEqual(tr.operator_targets(None), {})


if __name__ == '__main__':
    unittest.main()
