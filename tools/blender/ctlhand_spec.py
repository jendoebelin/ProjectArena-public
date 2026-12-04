"""THE CONTROLLER IN YOUR HAND: the glove's fingers, shared by tools/blender/make_props.py (their shapes) and
tools/build_open_assets.py (their bones: ctlhand.rig, and each finger's weights). No Blender in here.

The glove's frame is the lancer's (make_props.py: Blender X right, Y = aim forward, Z up): R across, F the aim forward
tilted 30 degrees down, U up the handle (60 degrees up from the aim). Each finger: knuckle, two joints and the tip as
(r, f, u), and its half-width there (m). The pad side of each finger is a little flatter than its width (FLAT).
"""
import math

U = (0.0, 0.5, 0.866)
F = (0.0, 0.866, -0.5)
R = (1.0, 0.0, 0.0)


def P(r, f, u):
    """(r, f, u) -> Blender (x, y, z)."""
    return tuple(R[k] * r + F[k] * f + U[k] * u for k in range(3))


def grip(p):
    """Blender (x, y, z) -> the props' frame space (x right, y up, -z forward: make_props.py main)."""
    return (p[0], p[2], -p[1])


FLAT = 0.86   # (each finger's depth, pad to back, over its width)

# index (round the trigger), middle (its tip on the grip button), ring, little, thumb (along the face onto the stick).
# The knuckles behind the handle under the back plate; the thumb's from inside its ball (make_props.py ctlhand)
FINGERS = (
    ([(0.034, 0.029, 0.052), (0.015, 0.056, 0.059), (-0.012, 0.058, 0.063), (-0.030, 0.044, 0.064)],
     (0.0092, 0.0087, 0.0079, 0.0070)),
    ([(0.036, 0.030, 0.031), (-0.002, 0.043, 0.030), (-0.023, 0.030, 0.029), (-0.023, 0.012, 0.028)],
     (0.0094, 0.0089, 0.0081, 0.0072)),
    ([(0.036, 0.028, 0.010), (0.000, 0.042, 0.009), (-0.020, 0.028, 0.008), (-0.020, 0.011, 0.007)],
     (0.0090, 0.0085, 0.0077, 0.0068)),
    ([(0.034, 0.024, -0.010), (0.004, 0.038, -0.011), (-0.013, 0.026, -0.012), (-0.014, 0.011, -0.013)],
     (0.0082, 0.0077, 0.0070, 0.0062)),
    ([(0.021, -0.030, 0.020), (0.016, -0.030, 0.044), (0.010, -0.013, 0.065), (0.009, 0.000, 0.085)],
     (0.0125, 0.0108, 0.0097, 0.0086)),
)


def _sub(a, b):
    return tuple(a[k] - b[k] for k in range(3))


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _unit(a):
    n = math.sqrt(sum(x * x for x in a))
    return tuple(x / n for x in a)


def bend_axis(pts):
    """A finger's bend axis (the joints' axis, across the finger): the mean of its two bends' normals, so a curl about it
    turns each bone further the way it already bends (a right-handed turn about it closes the finger)."""
    a, b, c = _sub(pts[1], pts[0]), _sub(pts[2], pts[1]), _sub(pts[3], pts[2])
    n1, n2 = _unit(_cross(a, b)), _unit(_cross(b, c))
    return _unit(tuple(n1[k] + n2[k] for k in range(3)))
