# Sharp corners brushed with a wide round nib: outside each corner the outline goes round in a smooth arc, inside it stays sharp.
# The thin red line is the path that was brushed. Run it with a document open (File > New first). Undo takes everything back.

import math

W = doc.page_width
H = doc.page_height
U = min(W, H) / 100  # sizes scale with the page
NIB = 5 * U
INK = (0.12, 0.12, 0.14, 1)
GUIDE = (0.95, 0.25, 0.2, 1)

ink = doc.add_layer("Brushed")
guides = doc.add_layer("Brushed paths")


def guide(points, closed):
    guides.add_path(points, closed=closed, fill=None, stroke=GUIDE, stroke_width=0.25 * U)


def open_stroke(corners):
    """A stroke as a pen would record it: a sample every unit or so along the way."""
    points = []
    for (x0, y0), (x1, y1) in zip(corners, corners[1:]):
        steps = max(12, int(math.hypot(x1 - x0, y1 - y0) / U))
        for k in range(steps):
            points.append((x0 + (x1 - x0) * k / steps, y0 + (y1 - y0) * k / steps))
    points.append(corners[-1])
    stroke = curvy.input.Stroke.from_arrays([p[0] for p in points], [p[1] for p in points], pressure=[1.0] * len(points))
    ink.add_stroke(stroke, width=NIB, fill=INK)
    guide(points, False)


def brushed(shape):
    """Puts the brush between a filled shape and the node that makes its outline (its generator)."""
    brush = doc.add_node("calligraphy", "brush", parent=doc.item_of(shape))  # in the shape's own object, beside its chain
    doc.set_param(brush, "width", NIB)
    doc.set_param(brush, "roundness", 100)
    doc.connect(doc.shape_node(shape), brush)
    doc.connect(brush, shape)
    guide(doc.points(shape), True)


# Open strokes: points of about 100, 53 and 17 degrees, from blunt to needle sharp.
for i, half_angle in enumerate((50.0, 26.5, 8.5)):
    cx = W * (0.22 + 0.3 * i)
    rise = 15 * U
    run = rise * math.tan(math.radians(half_angle))
    open_stroke([(cx - run, H * 0.12), (cx, H * 0.12 + rise), (cx + run, H * 0.12)])

# A zigzag, turning one way and then the other.
open_stroke([(W * (0.1 + 0.1 * i), H * (0.54 if i % 2 == 0 else 0.45)) for i in range(9)])

# The editor's own shapes, given by their corners alone: a rectangle, a triangle, an octagon and a five-pointed star.
r = 8 * U
brushed(ink.add_rect(W * 0.28 - r, H * 0.70 - r, 2 * r, 2 * r, fill=INK))
brushed(ink.add_polygon(W * 0.72, H * 0.70, 1.25 * r, 3, fill=INK))
brushed(ink.add_polygon(W * 0.28, H * 0.88, r, 8, fill=INK))
brushed(ink.add_star(W * 0.72, H * 0.88, 1.35 * r, 0.6 * r, points=5, fill=INK))

print("brushed 4 open strokes and 4 shapes with a", round(NIB, 1), "unit round nib")
