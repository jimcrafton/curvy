# Three lines that meet at one point: a python node whose lines name their points, so the middle is one point and not three.
# Press A (Direct Select) and drag the middle: all three ends go with it. Make Path in the Node panel turns the network into a path that
# still shares it.
# Run it with a document open (File > New first). The first cook asks whether the code may run, as pythonNodeBasics.py does.

layer = doc.add_layer("Network")
x, y = doc.page_width / 2, doc.page_height / 2

# A line to take the look and the shape object from; the python node takes its place.
shape = doc.item_of(layer.add_path([(x, y), (x + 10, y)], stroke=(0.2, 0.4, 0.8, 1), stroke_width=4, name="network"))
line = doc.shape_node(shape)
look = shape.network.consumers_of(line)[0]

network = doc.add_node("python", "lines", shape)
doc.set_string(network, "code", f"""import jitnodes

geo.resize_points(4)
geo.point_attrib("x")[:] = [{x}, {x} - 120, {x} + 120, {x}]
geo.point_attrib("y")[:] = [{y}, {y} - 80, {y} - 80, {y} + 140]
for end in (1, 2, 3):
    geo.add_indexed_primitive([0, end])      # point 0 is in all three
""")
doc.connect(network, look, 0)
doc.remove_node(line)

if selection is not None:
    selection.set(shape)
print("added", shape.name)
