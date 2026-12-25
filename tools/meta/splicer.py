"""Low-poly DNA Splicer drawn by code, for the placeholder icon only.

The HOME Menu banner uses the hand-made model in meta/splicer_model.gltf instead.

Modelled from scratch here (no game files), after the item's look across its
appearances: a twisted, three-sided spike with rounded corners, tapering to a
point; a flat, bevelled triangular top; and a long yellow crystal standing out of
the top along the axis. The body twists like a drill; white flat sides,
lavender rounded corners, lavender-tinted shadows.

Local axes: +X runs from the tip towards the crystal, centred on the pivot; the banner
spins the model about this axis. Units: the banner camera shows 10 screen
pixels per unit at z = 0.

mesh() returns flat-shaded triangles: (v0, v1, v2, colour_name), each vertex an
(x, y, z) tuple, wound counter-clockwise seen from outside.
"""
import math

LENGTH = 12.0          # tip to the top face
TOP_R = 4.4            # corner radius of the top
CORNER_CUT = 0.38      # how much of each corner is rounded off (0 = sharp triangle)
BANDS = 6              # twisted segments from the top down to the tip
TWIST = math.radians(75)   # total twist of the body, top to tip
GEM_LEN = 4.4          # crystal height above the top face
BEVEL = 0.9            # depth of the bevel around the top face
GEM_R = 1.6           # crystal half-width

PALETTE = {
    "white": (240, 240, 248),
    "lilac": (176, 172, 212),
    "lilac_dark": (128, 124, 168),
    "rim": (200, 200, 228),
    "gem": (248, 224, 88),
    "gem_dark": (216, 176, 48),
}
COLOURS = list(PALETTE)


def normal(a, b, c):
    ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
    vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
    n = (uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx)
    m = math.sqrt(n[0] ** 2 + n[1] ** 2 + n[2] ** 2) or 1.0
    return (n[0] / m, n[1] / m, n[2] / m)


def _tri(tris, a, b, c, col, ref):
    """Append a triangle wound so its normal points along ref (outwards)."""
    n = normal(a, b, c)
    if n[0] * ref[0] + n[1] * ref[1] + n[2] * ref[2] < 0:
        b, c = c, b
    tris.append((a, b, c, col))


def _centroid(*pts):
    return tuple(sum(p[i] for p in pts) / len(pts) for i in range(3))


def section():
    """Rounded triangle in the YZ plane at unit size: 9 points, each corner cut in three."""
    corners = [(math.cos(a), math.sin(a)) for a in (math.pi / 2, math.pi / 2 + 2 * math.pi / 3,
                                                    math.pi / 2 + 4 * math.pi / 3)]
    pts = []
    for i in range(3):
        p, prev, nxt = corners[i], corners[i - 1], corners[(i + 1) % 3]
        t = CORNER_CUT / 2
        a = (p[0] + (prev[0] - p[0]) * t, p[1] + (prev[1] - p[1]) * t)
        b = (p[0] * 0.93, p[1] * 0.93)        # the rounded point of the corner
        c = (p[0] + (nxt[0] - p[0]) * t, p[1] + (nxt[1] - p[1]) * t)
        pts += [a, b, c]
    return pts


SECTION = section()


def _ring(x, r, twist):
    c, s = math.cos(twist), math.sin(twist)
    return [(x, r * (u * c - v * s), r * (u * s + v * c)) for u, v in SECTION]


def _outward(pts):
    """Radial outward direction of a body face (from the axis through its centroid)."""
    _, cy, cz = _centroid(*pts)
    return (0.0, cy, cz)


def mesh():
    tris = []
    x_top = LENGTH / 2
    n = len(SECTION)

    # --- twisted body: BANDS segments from the top ring down to the point.
    # The radius follows a slightly convex curve, so the spike bulges a little.
    body_len = LENGTH - BEVEL
    rings = []
    for k in range(BANDS + 1):
        f = k / BANDS                          # 0 at the top, 1 at the tip
        x = (x_top - BEVEL) - f * body_len
        r = TOP_R * min(1.0, (1 - f) * 1.12) ** 0.9
        rings.append((x, r, TWIST * f))
    for k in range(BANDS):
        x0, r0, t0 = rings[k]
        x1, r1, t1 = rings[k + 1]
        top = _ring(x0, r0, t0)
        bot = _ring(x1, r1, t1) if r1 > 0 else [(x1, 0.0, 0.0)] * n
        for i in range(n):
            j = (i + 1) % n
            # flat sides alternate white/lilac band by band; corner facets a step darker
            # flat sides white, the rounded corner facets lilac; lighting does the rest
            col = "white" if i % 3 == 2 else "lilac"
            ref = _outward((top[i], top[j], bot[j], bot[i]))
            if bot[i] == bot[j]:
                _tri(tris, top[i], top[j], bot[i], col, ref)
            else:
                _tri(tris, top[i], top[j], bot[j], col, ref)
                _tri(tris, top[i], bot[j], bot[i], col, ref)

    # --- top: a bevel up to a flat triangular face
    outer = _ring(rings[0][0], TOP_R, 0.0)
    inner = _ring(x_top, TOP_R * 0.76, 0.0)
    for i in range(n):
        j = (i + 1) % n
        quad = (outer[i], outer[j], inner[j], inner[i])
        _, cy, cz = _centroid(*quad)
        ref = (0.8, cy * 0.4, cz * 0.4)
        _tri(tris, outer[i], outer[j], inner[j], "rim", ref)
        _tri(tris, outer[i], inner[j], inner[i], "rim", ref)
    centre = (x_top, 0.0, 0.0)
    for i in range(n):
        _tri(tris, inner[i], inner[(i + 1) % n], centre, "white", (1.0, 0.0, 0.0))

    # --- crystal: a long four-sided bipyramid on the axis, its waist just above the top
    waist_x = x_top + 0.8
    apex = (x_top + GEM_LEN, 0.0, 0.0)
    root = (x_top - 0.2, 0.0, 0.0)
    waist = [(waist_x, GEM_R * math.cos(a), GEM_R * math.sin(a))
             for a in (math.pi / 4 + k * math.pi / 2 for k in range(4))]
    gc = (waist_x, 0.0, 0.0)
    for k in range(4):
        a, b = waist[k], waist[(k + 1) % 4]
        for tip, col in ((apex, "gem" if k % 2 == 0 else "gem_dark"), (root, "gem_dark")):
            ctr = _centroid(tip, a, b)
            _tri(tris, tip, a, b, col, tuple(ctr[i] - gc[i] for i in range(3)))
    # centre the whole piece, crystal included, on the spin pivot
    dx = -GEM_LEN / 2
    return [tuple((p[0] + dx, p[1], p[2]) for p in t[:3]) + (t[3],) for t in tris]
