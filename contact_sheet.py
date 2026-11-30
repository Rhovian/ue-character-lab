"""Labelled image grids for review sheets."""
from PIL import Image, ImageDraw, ImageOps


def sheet(panels, path, width=480, height=480):
    canvas = Image.new('RGB', (width * len(panels[0]), (height + 30) * len(panels)), '#cccccc')
    draw = ImageDraw.Draw(canvas)
    for y, row in enumerate(panels):
        for x, (label, image) in enumerate(row):
            tile = ImageOps.contain(image.convert('RGB'), (width, height))
            canvas.paste(tile, (x * width + (width - tile.width) // 2, y * (height + 30) + 30))
            draw.text((x * width + 8, y * (height + 30) + 8), label, fill='black')
    canvas.save(path)
