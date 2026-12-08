# Builds Resources/samples/timelineDemo.curvy: a small animation to try the timeline on (keys, eases, holds, an expression).
#   curvy.exe --open Resources/samples/layersAndGroups.curvy --run Resources/samples/timelineDemo.py --exit-after-run -- <out.curvy>
# (the --open only gives the run a document to replace). Run it from the Python Script Editor too: it saves where args[0] says, or
# next to itself.
#
# What is in it (24 fps, frames 0..96):
#   Ball   - moves right (linear tx), bounces three times (ty eased at the tops, sharp on the ground), squashes on the first two landings.
#   Sun    - an 8-point star turned by an expression (rot = frame * 4): an expression track / violet curve.
#   Clock  - its Hand group ticks every 12 frames (held keys): a held column in the Xsheet.
#   Sky    - not animated.
import os

import jitnodes

FPS = 24.0


def xform(obj):
    return obj.network.find_node('objectXform')


def keys(node, param, frames_values):
    out = []
    for frame, value in frames_values:
        key = jitnodes.Keyframe()
        key.time = frame / FPS
        key.value = float(value)
        out.append(key)
    node.set_keyframes(param, out)


doc.new_blank('Timeline demo', 800, 600)
doc.fps = FPS
doc.frame_range = (0, 96)

sky = doc.add_layer('Sky')
sky.add_rect(0, 0, 800, 600, 0, fill=(0.62, 0.80, 0.95, 1.0))
sky.add_rect(0, 480, 800, 120, 0, fill=(0.36, 0.62, 0.30, 1.0))

sun = doc.add_layer('Sun')
sun.add_star(680, 110, 60, 30, 8, 0, fill=(1.0, 0.82, 0.20, 1.0))
sun.set_transform(px=680, py=110)
xform(sun).set_expression('rot', 'frame * 4')

clock = doc.add_layer('Clock')
clock.add_ellipse(150, 130, 60, 60, fill=(1.0, 1.0, 1.0, 1.0), stroke=(0.15, 0.15, 0.2, 1.0), stroke_width=4)
clock.add_circle(150, 130, 5, fill=(0.15, 0.15, 0.2, 1.0))
hand = clock.add_group('Hand')
hand.add_rect(147, 82, 6, 50, 3, fill=(0.85, 0.15, 0.15, 1.0))
hand.set_transform(px=150, py=130)
hand_xform = xform(hand)
keys(hand_xform, 'rot', [(frame, frame // 12 * 30) for frame in range(0, 97, 12)])
doc.set_key_interp([(hand_xform, 'rot', frame) for frame in range(0, 97, 12)], 'constant')

ball = doc.add_layer('Ball')
ball.add_circle(100, 440, 40, fill=(0.90, 0.25, 0.20, 1.0))
ball.set_transform(px=100, py=480)
ball_xform = xform(ball)
keys(ball_xform, 'tx', [(0, 0), (96, 600)])
bounce = [(0, -280), (16, 0), (32, -200), (48, 0), (64, -120), (80, 0), (96, 0)]
keys(ball_xform, 'ty', bounce)
doc.ease_keys([(ball_xform, 'ty', frame) for frame in (0, 32, 64)], ease_in=True, ease_out=True, influence=0.5)
keys(ball_xform, 'sy', [(0, 1), (14, 1), (16, 0.7), (19, 1), (46, 1), (48, 0.8), (51, 1)])
keys(ball_xform, 'sx', [(0, 1), (14, 1), (16, 1.25), (19, 1), (46, 1), (48, 1.15), (51, 1)])

target = args[0] if args else os.path.join(os.path.dirname(os.path.abspath(__file__)) if '__file__' in globals() else '.', 'timelineDemo.curvy')
print('saved', doc.save(target))
