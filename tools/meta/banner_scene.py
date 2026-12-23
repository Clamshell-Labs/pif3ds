"""HOME Menu banner scene: layout, title texture, and a small software renderer.

The renderer reproduces the HOME Menu banner camera (pycgfx's banner-camera.gltf:
eye at (0, 1, 44.786), 30 degree vertical FOV, 400x240) so previews match what
the console draws, and it rasterises the splicer for the 48x48 icon.
At z = 0 the camera maps exactly 10 screen pixels to one unit, so the title quad
sits there with one texel per screen pixel.
"""
import math

import numpy as np
from PIL import Image

import label_font
import splicer

W, H = 400, 240
EYE = np.array([0.0, 1.0, 44.786])
YFOV = 0.523599
PX_PER_UNIT = 10.0

# Splicer placement: tip to the lower left at the item icon's 45-degree angle,
# leaning its head a little towards the viewer.
SPLICER_POS = (0.0, -1.4, 0.0)
TILT_Z = 45.0          # degrees, about the view axis
TILT_Y = -25.0         # degrees, swings the head towards the camera
SPLICER_SCALE = 1.25  # model units -> scene units
SPIN_SECONDS = 4.0     # one full turn about the splicer's own long axis

# Directional light, given as the direction the light travels (CGFX convention):
# from the upper left, in front.
LIGHT_DIR = np.array([0.45, -0.55, -0.70])
LIGHT_DIR = LIGHT_DIR / np.linalg.norm(LIGHT_DIR)
AMBIENT = (0.46, 0.45, 0.58)   # lavender-tinted shadows (r, g, b)
DIFFUSE = 0.70

# Title
TITLE = "POKéMON INFINITE FUSION"
TITLE_TEX = (256, 32)          # power-of-two texture, one texel per screen pixel
TITLE_TOP_Y = 12.0             # world y of the texture's top edge (10 px below the screen top)
INK = (248, 248, 248)
INK_LOW = (176, 236, 240)      # lower rows of the letters: light Fusion Lab teal
OUTLINE = (16, 60, 72)
SHADOW = (24, 127, 136)        # Fusion Lab deep teal


# --------------------------------------------------------------------- maths
def rot_x(a):
    c, s = math.cos(a), math.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def rot_y(a):
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rot_z(a):
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def tilt_matrix():
    return rot_z(math.radians(TILT_Z)) @ rot_y(math.radians(TILT_Y))


def tilt_quaternion():
    """(x, y, z, w) of tilt_matrix(), for glTF."""
    qz = (0, 0, math.sin(math.radians(TILT_Z) / 2), math.cos(math.radians(TILT_Z) / 2))
    qy = (0, math.sin(math.radians(TILT_Y) / 2), 0, math.cos(math.radians(TILT_Y) / 2))
    return quat_mul(qz, qy)


def quat_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


# --------------------------------------------------------------------- title
def text_width(text):
    return sum(len(label_font.G[ch][0]) + 1 for ch in text) - 1


def title_texture():
    """RGBA title strip: 11 px label face, 1 px outline, 1 px deep-teal drop shadow."""
    tw, th = TITLE_TEX
    ink = np.zeros((th, tw), bool)
    x = (tw - text_width(TITLE)) // 2
    y = (th - 11) // 2 - 1
    for ch in TITLE:
        rows = label_font.G[ch]
        for r, row in enumerate(rows):
            for c, bit in enumerate(row):
                if bit == "#":
                    ink[y + r, x + c] = True
        x += len(rows[0]) + 1
    img = np.zeros((th, tw, 4), np.uint8)

    def dilate(m):
        o = m.copy()
        o[1:, :] |= m[:-1, :]
        o[:-1, :] |= m[1:, :]
        o[:, 1:] |= m[:, :-1]
        o[:, :-1] |= m[:, 1:]
        return o

    outline = dilate(ink)
    shadow = np.zeros_like(outline)
    shadow[1:, 1:] = outline[:-1, :-1]
    img[shadow & ~outline] = (*SHADOW, 255)
    img[outline] = (*OUTLINE, 255)
    rows = np.arange(th)[:, None]
    low = rows >= y + 6
    img[ink & ~low] = (*INK, 255)
    img[ink & low] = (*INK_LOW, 255)
    return Image.fromarray(img, "RGBA")


def title_quad():
    """World-space corners (top-left, top-right, bottom-right, bottom-left) of the title quad."""
    tw, th = TITLE_TEX
    hw = tw / PX_PER_UNIT / 2
    top = TITLE_TOP_Y
    bot = top - th / PX_PER_UNIT
    return [(-hw, top, 0.0), (hw, top, 0.0), (hw, bot, 0.0), (-hw, bot, 0.0)]


# --------------------------------------------------------------------- renderer
def project(pts, w=W, h=H):
    """World points (N,3) -> screen (N,2) and view depth (N,)."""
    v = pts - EYE
    f = (h / 2) / math.tan(YFOV / 2)
    z = -v[:, 2]
    sx = w / 2 + f * v[:, 0] / z
    sy = h / 2 - f * v[:, 1] / z
    return np.stack([sx, sy], 1), z


def lit(rgb, d):
    """Colour of a face whose diffuse term (n . -L) is d."""
    return tuple(int(round(c * min(1.0, a + DIFFUSE * max(0.0, d)))) for c, a in zip(rgb, AMBIENT))


def splicer_world_tris(angle, pos=SPLICER_POS, tilt=None, scale=SPLICER_SCALE):
    m = (tilt if tilt is not None else tilt_matrix()) @ rot_x(angle) * scale
    p = np.array(pos)
    out = []
    for a, b, c, col in splicer.mesh():
        tri = np.array([a, b, c]) @ m.T + p
        out.append((tri, col))
    return out


def rasterise(tris, w=W, h=H, img=None, zbuf=None, flat=None, eye_proj=project):
    """tris: list of (3x3 world array, colour name). Draws lit, flat-shaded, no AA.
    flat: optional dict colour name -> function(diffuse term) -> rgb for posterised output."""
    if img is None:
        img = np.zeros((h, w, 4), np.uint8)
    if zbuf is None:
        zbuf = np.full((h, w), np.inf)
    for tri, col in tris:
        n = np.cross(tri[1] - tri[0], tri[2] - tri[0])
        n = n / (np.linalg.norm(n) or 1)
        centre = tri.mean(0)
        if n @ (EYE - centre) <= 0:
            continue  # back face
        s, z = eye_proj(tri, w, h)
        d = max(0.0, float(-LIGHT_DIR @ n))
        rgb = flat[col](d) if flat else lit(splicer.PALETTE[col], d)
        x0 = max(int(math.floor(s[:, 0].min())), 0)
        x1 = min(int(math.ceil(s[:, 0].max())), w - 1)
        y0 = max(int(math.floor(s[:, 1].min())), 0)
        y1 = min(int(math.ceil(s[:, 1].max())), h - 1)
        if x0 > x1 or y0 > y1:
            continue
        ys, xs = np.mgrid[y0:y1 + 1, x0:x1 + 1]
        px, py = xs + 0.5, ys + 0.5
        (ax, ay), (bx, by), (cx, cy) = s
        area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
        if abs(area) < 1e-9:
            continue
        w0 = ((bx - px) * (cy - py) - (by - py) * (cx - px)) / area
        w1 = ((cx - px) * (ay - py) - (cy - py) * (ax - px)) / area
        w2 = 1 - w0 - w1
        inside = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
        depth = w0 * z[0] + w1 * z[1] + w2 * z[2]
        sub = zbuf[y0:y1 + 1, x0:x1 + 1]
        hit = inside & (depth < sub)
        sub[hit] = depth[hit]
        img[y0:y1 + 1, x0:x1 + 1][hit] = (*rgb, 255)
    return img, zbuf


def render_frame(angle, background=(208, 216, 224)):
    """Full 400x240 preview of the banner at a given spin angle (radians)."""
    img = np.zeros((H, W, 4), np.uint8)
    img[:] = (*background, 255)
    layer, _ = rasterise(splicer_world_tris(angle))
    # title, pasted at its exact pixel position (1 texel = 1 px at z = 0)
    tl = title_quad()[0]
    s, _ = project(np.array([tl]))
    sx, sy = s[0]
    out = Image.fromarray(img, "RGBA")
    out.alpha_composite(Image.fromarray(layer, "RGBA"))
    out.alpha_composite(title_texture(), (int(round(sx)), int(round(sy))))
    return out
