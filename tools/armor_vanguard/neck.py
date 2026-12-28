"""Seal Vanguard's Far head joint using only the original weighted skin vertices."""
import numpy as np


# Arena 0.3.32 slot 2. The Far head meshes and top retain different points on
# the same Near ring (80 male, 72 female). For every chord on either side,
# fan to all intervening ring points used by any Far variant, dropping
# duplicate triangles. Keep the male UV split at coincident IDs 6043/6044.
_BRIDGES = {
    'm': (
        (5937, 5930, 5933), (5933, 5913, 5923), (5933, 5923, 5948),
        (5913, 5923, 5948), (5923, 5948, 5990), (5948, 5990, 6043),
        (6044, 6079, 6121), (6121, 6146, 6156), (6121, 6156, 6149),
        (6121, 6149, 6139), (6146, 6156, 6149), (6156, 6149, 6139),
        (6139, 6132, 6100), (6100, 6080, 6036), (6080, 6036, 6018),
        (6036, 6018, 5989), (6036, 5989, 5969),
    ),
    'f': (
        (6591, 6565, 6528), (6565, 6528, 6513), (6528, 6513, 6512),
        (6528, 6512, 6518), (6528, 6518, 6536), (6528, 6536, 6558),
        (6513, 6512, 6518), (6513, 6518, 6536), (6512, 6518, 6536),
        (6512, 6536, 6558), (6518, 6536, 6558), (6666, 6688, 6706),
        (6666, 6706, 6711), (6666, 6711, 6696), (6688, 6706, 6711),
        (6688, 6711, 6696), (6706, 6711, 6696), (6711, 6696, 6659),
        (6696, 6659, 6631), (6659, 6631, 6625), (6659, 6625, 6611),
        (6631, 6625, 6611), (6631, 6611, 6591), (6625, 6611, 6591),
        (6611, 6591, 6565),
    ),
}


def seal(v):
    """Append the bridge strips to the Far skin section only."""
    skin = v.far[4]
    strip = np.asarray(_BRIDGES[v.sex], dtype=skin.dtype)
    strip = strip + int(v.near[4].min()) - (5815 if v.sex == "m" else 6419)
    assert np.isin(strip, v.near[4]).all() and (v.p[strip, 1] > 50).all()
    # Far skin is culled, and the strips can turn over when the neck bends.
    patch = np.vstack((strip, strip[:, ::-1]))
    if not np.array_equal(skin[-len(patch):], patch):
        assert len(skin) == {'m': 200, 'f': 188}[v.sex]
        v.far[4] = np.vstack((skin, patch))
