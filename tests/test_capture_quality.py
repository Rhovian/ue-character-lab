"""Real blown-out UE captures must fail even though their bloom has many colors."""
import sys
import unittest
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts/unreal'))
from capture_quality import validate_frame

FIXTURES = Path(__file__).resolve().parent / 'fixtures/captures'


def load(name):
    with Image.open(FIXTURES / name) as image:
        return list(image.convert('RGB').get_flattened_data()), *image.size


class CaptureQualityTests(unittest.TestCase):
    def test_rejects_real_blown_out_frames_despite_bloom_color_variation(self):
        for name in ['blown-proxy-front.png', 'blown-reference-left.png']:
            with self.subTest(frame=name):
                pixels, width, height = load(name)
                self.assertGreaterEqual(len(set(pixels[::32])), 8)  # old check incorrectly passed
                with self.assertRaisesRegex(ValueError, 'overexposed'):
                    validate_frame(pixels, width, height)

    def test_rejects_near_white_low_contrast_without_hard_clipping(self):
        pixels = [(239 + i % 11,) * 3 for i in range(10000)]
        with self.assertRaisesRegex(ValueError, 'overexposed'):
            validate_frame(pixels, 100, 100)

    def test_accepts_readable_head(self):
        validate_frame(*load('readable-head.png'))

    def test_rejects_flat_or_dark_frame(self):
        for level in [0, 120]:
            with self.subTest(level=level), self.assertRaisesRegex(ValueError, '[Bb]lank|contrast'):
                validate_frame([(level,) * 3] * 10000, 100, 100)
