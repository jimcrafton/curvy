# Run inside curvy's Python console by test_curvy_peninput.py: reads the cooked artwork (doc.artwork()) to measure how thick a drawn stroke is.
def cnt():
    g = doc.artwork()
    return 0 if g is None else len(g.point_attrib("x"))


def th(k):
    """Vertical extent of the outline points from index k on, near the left fifth and the right fifth of its width."""
    g = doc.artwork()
    xs = list(g.point_attrib("x"))[k:]
    ys = list(g.point_attrib("y"))[k:]
    x0, x1 = min(xs), max(xs)
    w = (x1 - x0) * 0.2

    def extent(lo, hi):
        sel = [y for x, y in zip(xs, ys) if lo <= x <= hi]
        return round(float(max(sel) - min(sel)), 2)

    return [extent(x0, x0 + w), extent(x1 - w, x1)]
