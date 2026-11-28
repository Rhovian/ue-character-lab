"""LDR diagnostic checks shared by capture and tracking; no Unreal dependency."""
from statistics import quantiles

QUALITY_VERSION = 1


class CaptureQualityError(ValueError):
    def __init__(self, reason, metrics):
        self.metrics = metrics
        super().__init__(f'{reason}: {metrics}')


def validate_frame(pixels, width, height):
    """Reject clipping/low contrast in the framed head; this is not landmark detection."""
    if width < 2 or height < 2 or len(pixels) != width * height:
        raise ValueError('Capture pixel count does not match dimensions')
    colors, luminance = set(), []
    clipped = central_clipped = central_count = samples = 0
    # Sample a fixed two-pixel grid. The central head ROI excludes most background;
    # a whole-frame color count alone mistakes bloom gradients for facial detail.
    for y in range(0, height, 2):
        for x in range(0, width, 2):
            pixel = pixels[y * width + x]
            r, g, b = (pixel.r, pixel.g, pixel.b) if hasattr(pixel, 'r') else pixel[:3]
            colors.add((r, g, b))
            near_white = min(r, g, b) >= 250
            clipped += near_white
            samples += 1
            if .30 * width <= x < .70 * width and .30 * height <= y < .68 * height:
                central_count += 1
                central_clipped += near_white
                value = (54 * r + 183 * g + 19 * b) // 256
                if value > 8:
                    luminance.append(value)
    metrics = {'version': QUALITY_VERSION, 'clipped_fraction': clipped / samples,
               'central_clipped_fraction': central_clipped / max(1, central_count),
               'central_foreground_fraction': len(luminance) / max(1, central_count)}
    if len(colors) < 8 or len(luminance) < max(2, .05 * central_count):
        raise CaptureQualityError('Blank/near-blank capture', metrics)
    # statistics.quantiles is available in editor Python; no NumPy/Pillow required.
    # https://docs.python.org/3.11/library/statistics.html#statistics.quantiles
    percentiles = quantiles(luminance, n=20, method='inclusive')
    low, high = percentiles[0], percentiles[-1]
    metrics.update(central_p05=low, central_p95=high, central_contrast=high - low)
    if metrics['clipped_fraction'] > .10 or metrics['central_clipped_fraction'] > .08:
        raise CaptureQualityError('overexposed capture (clipped head surface)', metrics)
    if high >= 245 and high - low < 24:
        raise CaptureQualityError('overexposed capture (near-white face lacks contrast)', metrics)
    if high - low < 16:
        raise CaptureQualityError('Low-contrast capture; facial features are not readable', metrics)
    return metrics
