# Run inside curvy's Python console by test_curvy_peninput.py: reads the cooked artwork (doc.artwork()) to measure how thick a drawn stroke is.
def cnt():
    g = doc.artwork()
    return 0 if g is None else len(g.point_attrib("x"))


def th(k):
    """Vertical thickness at 10%, 50% and 90% of the width of the stroke whose outline (one closed cubic) starts at point index k. The curve is
    measured, not its control points, which stand well outside it."""
    g = doc.artwork()
    p = list(zip(g.point_attrib("x"), g.point_attrib("y")))[k:]
    curve = []
    for i in range(0, len(p), 3):
        c = [p[i], p[i + 1], p[i + 2], p[(i + 3) % len(p)]]
        for step in range(400):
            t = step / 400.0
            b = [(1 - t) ** 3, 3 * (1 - t) ** 2 * t, 3 * (1 - t) * t ** 2, t ** 3]
            curve.append(tuple(sum(float(b[j] * c[j][axis]) for j in range(4)) for axis in (0, 1)))
    x0, x1 = min(x for x, y in curve), max(x for x, y in curve)

    def extent(at):
        middle, half = x0 + (x1 - x0) * at, (x1 - x0) * 0.01
        sel = [y for x, y in curve if abs(x - middle) <= half]
        return round(max(sel) - min(sel), 2)

    return [extent(0.1), extent(0.5), extent(0.9)]
