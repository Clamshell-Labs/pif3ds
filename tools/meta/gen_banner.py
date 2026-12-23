#!/usr/bin/env python3
"""Build the 3D HOME Menu banner: the Infinite Fusion logo on top and the
DNA Splicer model (meta/splicer_model.gltf) underneath.

Usage: python3 tools/meta/gen_banner.py <logo.png> <out.cgfx> [--gltf <scene.gltf>]
       python3 tools/meta/gen_banner.py --sound <in.wav> <out.wav>

The splicer is held at the angle of the SteamGridDB splicer icon (tip to the
lower left, crystal to the upper right, top leaning towards the viewer), with
its middle on the vertical axis through the origin. The HOME Menu itself turns
every 3D banner about that axis, one turn per 10 seconds (pokeplatinum-3ds,
tested on a New 3DS XL), so the banner does not add a turn of its own. The
logo sits on a quad at z = 0, where the HOME Menu camera (pycgfx's
banner-camera.gltf: eye (0, 1, 44.786), 30 degree FOV, 400x240) maps one unit
to 10 screen pixels.

The scene goes to glTF, then through the vendored pycgfx (MIT,
tools/meta/third_party/pycgfx) to CGFX. pycgfx's output as it is breaks the
real HOME Menu. What this follows, from other homebrew's hardware tests
(CBC for YANBF by daaaaavia, MIT; 3dsDL's resources/banner/README.md and
docs/HARDWARE.md; pokeplatinum-3ds's tools/banner3d/README.md; 3ds-d2):

  1. every mesh names the bone it hangs from (mesh_node_name), and mesh and
     shape names are unique (blank names crashed 3dsDL's first build);
  2. every name lookup resolves: the bone tree is rebuilt, and every
     dictionary is walked the way the console looks names up (a stale bone
     tree crashed 3dsDL's second build and our first, data abort in "menu");
  3. no blended transparency: the logo is an alpha cut-out (MASK). A blended
     wordmark drew one frame and then froze the HOME Menu for 3dsDL, as it
     did for us (2026-12-23); pokeplatinum-3ds froze it with a big
     see-through card;
  4. the logo is a Y-axis billboard, so it faces the viewer as the HOME Menu
     turns the model;
  5. no empty holder bones; the splicer's tilt, scale and pivot are baked
     into one merged mesh on one bone. That bone keeps a still animation
     (rotation held at 0), the animated layout the working banners use;
  6. at most 2,000 triangles, textures at most 256 px, under 512 KiB, and
     everything stays in the safe area (1.5 units in from the left, right and
     bottom, below y = 11) at every angle of the HOME Menu's turn;
  7. banner sound is stereo, 44.1 kHz, at most 3 seconds (`--sound` converts
     meta/banner.wav).

`make banner-3d` runs this; the output holds the logo, so it stays in build/.
Requires Pillow and gltflib.
"""
import base64
import io
import json
import math
import struct
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE / "third_party" / "pycgfx"))

import gltflib  # noqa: E402
from PIL import Image  # noqa: E402

import main as pycgfx  # noqa: E402  (third_party/pycgfx/main.py)
from cgfx.shared import ColorFloat, Vector3  # noqa: E402
from cgfx.sobj import BillboardMode  # noqa: E402

MODEL = ROOT / "meta" / "splicer_model.gltf"
MAX_CGFX = 0x80000

# --- layout (world units; 10 px per unit at z = 0; screen centre is y = 1)
LOGO_TEX = (256, 128)          # texture size; the logo is fitted inside at 1 texel = 1 px
LOGO_FIT = (176, 100)
LOGO_TOP_Y = 10.8              # just under the HOME Menu status bar (y = 11)
SPLICER_POS = (0.0, -3.9, 0.0)
SPLICER_SCALE = 11.0           # model units -> world units (the model is ~1.2 tall)
PIVOT_Y = 0.6                  # model-space point on the long (Y) axis kept on the turning axis
TILT_Z = -45.0                 # degrees: long axis from straight up to up-right
TILT_X = 25.0                  # degrees: top of the splicer leans towards the viewer
HOLD_SECONDS = 10.0            # length of the still animation (one HOME Menu turn)
MAX_TRIANGLES = 2000
SAFE_X = 18.5                  # |x| at z = 0 (the screen is +-20)
SAFE_BOTTOM = -9.5             # the screen's bottom is y = -11
SAFE_TOP = 11.0                # the HOME Menu status bar starts here
EYE = (0.0, 1.0, 44.786)

LIGHT_DIR = (0.45, -0.55, -0.70)     # direction the light travels: from upper left, in front
AMBIENT = (0.55, 0.55, 0.62)
DIFFUSE = 0.60


def rot_x(deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return [[1, 0, 0], [0, c, -s], [0, s, c]]


def rot_z(deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return [[c, -s, 0], [s, c, 0], [0, 0, 1]]


def matmul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


def apply(m, v):
    return [sum(m[i][k] * v[k] for k in range(3)) for i in range(3)]


def normalise(v):
    n = math.sqrt(sum(c * c for c in v)) or 1.0
    return [c / n for c in v]


def quat_y(angle):
    return [0.0, math.sin(angle / 2), 0.0, math.cos(angle / 2)]


def read_accessor(g, buf, index):
    acc = g["accessors"][index]
    view = g["bufferViews"][acc["bufferView"]]
    n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[acc["type"]]
    fmt = {5126: "f", 5123: "H", 5125: "I", 5121: "B"}[acc["componentType"]]
    size = struct.calcsize(fmt)
    stride = view.get("byteStride", size * n)
    base = view.get("byteOffset", 0) + acc.get("byteOffset", 0)
    rows = [struct.unpack_from("<" + fmt * n, buf, base + i * stride) for i in range(acc["count"])]
    return [r[0] for r in rows] if n == 1 else rows


def merged_splicer(g):
    """The model's parts as one triangle list: tilted, scaled, pivot point at the origin."""
    if len(g["buffers"]) != 1 or "uri" not in g["buffers"][0]:
        sys.exit("expected the model's data in one embedded buffer")
    buf = base64.b64decode(g["buffers"][0]["uri"].split(",", 1)[1])
    tilt = matmul(rot_z(TILT_Z), rot_x(TILT_X))
    pos, nrm, uv, idx = [], [], [], []
    for node in g["nodes"]:
        if "mesh" not in node:
            continue
        if "rotation" in node or "scale" in node or "matrix" in node or "children" in node:
            sys.exit(f"model node {node.get('name')}: expected a flat list of translated parts")
        t = node.get("translation", [0, 0, 0])
        for prim in g["meshes"][node["mesh"]]["primitives"]:
            if prim.get("material", 0) != 0:
                sys.exit("expected every part to use the model's one material")
            a = prim["attributes"]
            base = len(pos)
            for p in read_accessor(g, buf, a["POSITION"]):
                local = [p[0] + t[0], p[1] + t[1] - PIVOT_Y, p[2] + t[2]]
                pos.append([c * SPLICER_SCALE for c in apply(tilt, local)])
            nrm += [normalise(apply(tilt, n)) for n in read_accessor(g, buf, a["NORMAL"])]
            uv += [list(u) for u in read_accessor(g, buf, a["TEXCOORD_0"])]
            idx += [base + i for i in read_accessor(g, buf, prim["indices"])]
    if len(pos) > 0xFFFF:
        sys.exit("model has too many vertices for 16-bit indices")
    return pos, nrm, uv, idx


def data_uri(mime, data):
    return f"data:{mime};base64," + base64.b64encode(data).decode()


def logo_texture(logo_path):
    logo = Image.open(logo_path).convert("RGBA")
    bbox = logo.getchannel("A").getbbox()
    if bbox:
        logo = logo.crop(bbox)
    k = min(LOGO_FIT[0] / logo.width, LOGO_FIT[1] / logo.height)
    logo = logo.resize((round(logo.width * k), round(logo.height * k)), Image.LANCZOS)
    tex = Image.new("RGBA", LOGO_TEX, (0, 0, 0, 0))
    tex.alpha_composite(logo, ((LOGO_TEX[0] - logo.width) // 2, 0))
    b = io.BytesIO()
    tex.save(b, "PNG")
    return b.getvalue()


def project(p):
    """World point -> its place on the z = 0 plane as the banner camera sees it."""
    k = EYE[2] / (EYE[2] - p[2])
    return EYE[0] + (p[0] - EYE[0]) * k, EYE[1] + (p[1] - EYE[1]) * k


def check_layout(pos, idx, logo_rows):
    if len(idx) // 3 + 2 > MAX_TRIANGLES:
        sys.exit(f"{len(idx) // 3 + 2} triangles; keep the banner under {MAX_TRIANGLES}")
    lo_x = hi_x = 0.0
    lo_y, hi_y = math.inf, -math.inf
    for step in range(72):                     # the HOME Menu's turn, every 5 degrees
        a = 2 * math.pi * step / 72
        c, s = math.cos(a), math.sin(a)
        for x, y, z in pos:
            wx, wz = c * x + s * z, -s * x + c * z
            sx, sy = project((wx + SPLICER_POS[0], y + SPLICER_POS[1], wz + SPLICER_POS[2]))
            lo_x, hi_x = min(lo_x, sx), max(hi_x, sx)
            lo_y, hi_y = min(lo_y, sy), max(hi_y, sy)
    top, bottom = logo_rows
    print(f"  splicer x {lo_x:.1f}..{hi_x:.1f}, y {lo_y:.1f}..{hi_y:.1f}; logo y {bottom:.1f}..{top:.1f}")
    if lo_x < -SAFE_X or hi_x > SAFE_X or lo_y < SAFE_BOTTOM or max(hi_y, top) > SAFE_TOP:
        sys.exit("part of the banner leaves the safe area while the HOME Menu turns it")


def logo_rows(logo_png):
    """World y of the logo's top and bottom visible rows."""
    alpha = Image.open(io.BytesIO(logo_png)).getchannel("A")
    box = alpha.point(lambda a: 255 if a >= 128 else 0).getbbox()
    return LOGO_TOP_Y - box[1] / 10, LOGO_TOP_Y - box[3] / 10


def build_scene(logo_path):
    src = json.loads(MODEL.read_text())
    pos, nrm, uv, idx = merged_splicer(src)
    logo_png = logo_texture(logo_path)
    check_layout(pos, idx, logo_rows(logo_png))

    data = bytearray()
    views, accs = [], []

    def add(fmt, rows, comp, typ, target=None, minmax=False):
        while len(data) % 4:
            data.append(0)
        off = len(data)
        for r in rows:
            data.extend(struct.pack(fmt, *r) if isinstance(r, (list, tuple)) else struct.pack(fmt, r))
        view = {"buffer": 0, "byteOffset": off, "byteLength": len(data) - off}
        if target:
            view["target"] = target
        views.append(view)
        acc = {"bufferView": len(views) - 1, "byteOffset": 0, "componentType": comp,
               "count": len(rows), "type": typ}
        if minmax:
            cols = list(zip(*rows)) if isinstance(rows[0], (list, tuple)) else [rows]
            acc["min"] = [min(c) for c in cols]
            acc["max"] = [max(c) for c in cols]
        accs.append(acc)
        return len(accs) - 1

    splicer = {"POSITION": add("<3f", pos, 5126, "VEC3", 34962, minmax=True),
               "NORMAL": add("<3f", nrm, 5126, "VEC3", 34962),
               "TEXCOORD_0": add("<2f", uv, 5126, "VEC2", 34962)}
    splicer_idx = add("<H", idx, 5123, "SCALAR", 34963)

    tw, th = LOGO_TEX[0] / 10, LOGO_TEX[1] / 10
    top, bot = LOGO_TOP_Y, LOGO_TOP_Y - th
    quad = [(-tw / 2, top, 0), (tw / 2, top, 0), (tw / 2, bot, 0), (-tw / 2, bot, 0)]
    logo = {"POSITION": add("<3f", quad, 5126, "VEC3", 34962, minmax=True),
            "NORMAL": add("<3f", [(0, 0, 1)] * 4, 5126, "VEC3", 34962),
            "TEXCOORD_0": add("<2f", [(0, 0), (1, 0), (1, 1), (0, 1)], 5126, "VEC2", 34962)}
    logo_idx = add("<H", [0, 2, 1, 0, 3, 2], 5123, "SCALAR", 34963)

    t_in = add("<f", [0.0, HOLD_SECONDS], 5126, "SCALAR", minmax=True)
    q_out = add("<4f", [quat_y(0.0), quat_y(0.0)], 5126, "VEC4")

    splicer_png = base64.b64decode(src["images"][0]["uri"].split(",", 1)[1])
    smp = (src.get("samplers") or [{}])[0]
    return {
        "asset": {"version": "2.0", "generator": "pif3ds gen_banner.py (model: Clamshell Labs, Blockbench)"},
        "scene": 0,
        "scenes": [{"nodes": [0, 1]}],
        "nodes": [{"name": "Logo", "mesh": 0},
                  {"name": "Splicer", "mesh": 1, "translation": list(SPLICER_POS)}],
        "meshes": [{"name": "Logo", "primitives": [{"attributes": logo, "indices": logo_idx, "material": 0}]},
                   {"name": "Splicer", "primitives": [{"attributes": splicer, "indices": splicer_idx,
                                                       "material": 1}]}],
        "materials": [
            {"name": "LogoMat", "alphaMode": "MASK", "alphaCutoff": 0.5,
             "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0, "roughnessFactor": 1}},
            {"name": "SplicerMat", "alphaMode": "MASK", "alphaCutoff": 0.5, "doubleSided": True,
             "pbrMetallicRoughness": {"baseColorTexture": {"index": 1}, "metallicFactor": 0, "roughnessFactor": 1}},
        ],
        "textures": [{"name": "logo", "sampler": 0, "source": 0},
                     {"name": "splicer", "sampler": 1, "source": 1}],
        "samplers": [{"magFilter": 9729, "minFilter": 9729, "wrapS": 33071, "wrapT": 33071},
                     {"magFilter": smp.get("magFilter", 9728), "minFilter": smp.get("minFilter", 9728),
                      "wrapS": 33071, "wrapT": 33071}],
        "images": [{"name": "logo", "uri": data_uri("image/png", logo_png)},
                   {"name": "splicer", "uri": data_uri("image/png", splicer_png)}],
        "animations": [{"name": "Hold",
                        "channels": [{"sampler": 0, "target": {"node": 1, "path": "rotation"}}],
                        "samplers": [{"input": t_in, "output": q_out, "interpolation": "LINEAR"}]}],
        "accessors": accs,
        "bufferViews": views,
        "buffers": [{"byteLength": len(data), "uri": data_uri("application/octet-stream", bytes(data))}],
    }


def lookup_failures(info):
    """Names that a console lookup in this dictionary would not find. Walks the
    Patricia tree as NintendoWare does (the root's reference bit is the highest)."""
    nodes = info.dict.nodes

    def bit(name, index):
        raw = name.encode()
        return index // 8 < len(raw) and (raw[index // 8] >> (index & 7)) & 1

    def refbit(i):
        return math.inf if i == 0 else nodes[i].refbit

    failures = []
    for entry in nodes[1:]:
        current, nxt = 0, nodes[0].left_index
        while refbit(current) > refbit(nxt):
            current = nxt
            node = nodes[current]
            nxt = node.right_index if bit(entry.name, node.refbit) else node.left_index
        if nodes[nxt] is not entry:
            failures.append(entry.name)
    return failures


def convert(scene_json):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "banner.gltf"
        path.write_text(json.dumps(scene_json))
        gltf = gltflib.GLTF.load(str(path), load_file_resources=True)
    cgfx = pycgfx.convert_gltf(gltf)
    model = cgfx.data.models["COMMON"]

    model.skeleton.bones.dict.regenerate()                       # fix 2
    bones = list(model.skeleton.bones)
    materials = list(model.materials)
    for mesh in model.meshes.data.contents:                      # fixes 1 and 4
        shape = model.shapes.data.contents[mesh.shape_index]
        bone = bones[shape.primitive_sets.data.contents[0].related_bones.data.contents[0]]
        mesh.mesh_node_name = bone
        mesh.name = shape.name = f"{bone}_{materials[mesh.material_index]}"

    logo = model.materials["LogoMat"]
    for i in (1, 2):   # unlit: texture colour straight through
        tc = logo.fragment_shader.texture_combiners[i]
        tc.src_rgb = 0x00F
        tc.combine_rgb = 0
    model.skeleton.bones["Logo"].billboard_mode = BillboardMode.YAxial
    splicer = model.materials["SplicerMat"]
    splicer.material_color.ambient = ColorFloat(*AMBIENT, 1)
    splicer.material_color.diffuse = ColorFloat(DIFFUSE, DIFFUSE, DIFFUSE, 1)
    for name in cgfx.data.lights:
        cgfx.data.lights[name].position_or_direction = Vector3(*LIGHT_DIR)

    if any(model.materials[m].transluscency_kind for m in model.materials):
        sys.exit("a material is translucent; banners must use opaque or MASK materials")
    anim = cgfx.data.skeletal_animations["COMMON"]
    anim.looping = True
    if list(anim.member_animations_data) != ["Splicer"]:
        sys.exit(f"expected only the splicer animated, got {list(anim.member_animations_data)}")
    for name in cgfx.data.textures:
        tex = cgfx.data.textures[name]
        if max(tex.width, tex.height) > 256:
            sys.exit(f"texture {name} is over 256 px")

    tables = {
        "models": cgfx.data.models, "textures": cgfx.data.textures, "luts": cgfx.data.lookup_tables,
        "lights": cgfx.data.lights, "scenes": cgfx.data.scenes, "animations": cgfx.data.skeletal_animations,
        "bones": model.skeleton.bones, "materials": model.materials,
        "animation groups": model.animation_group_descriptions,
        "animated members": cgfx.data.skeletal_animations["COMMON"].member_animations_data,
    }
    for group in model.animation_group_descriptions:
        tables[f"animation group {group}"] = model.animation_group_descriptions[group].members
    for label, info in tables.items():
        failures = lookup_failures(info)
        if failures:
            sys.exit(f"a console lookup in {label} would not find: {', '.join(failures)}")
    for mesh in model.meshes.data.contents:
        print(f"  mesh {mesh.name} on bone {mesh.mesh_node_name}")
    return pycgfx.write(cgfx)


def stereo_sound(src, dst, rate=44100, max_seconds=3.0):
    """The banner sound as 16-bit stereo at 44.1 kHz (linear resampling)."""
    import wave
    with wave.open(str(src)) as w:
        ch, width, in_rate = w.getnchannels(), w.getsampwidth(), w.getframerate()
        raw = w.readframes(w.getnframes())
    if width != 2 or ch not in (1, 2):
        sys.exit("banner sound: expected 16-bit mono or stereo")
    samples = struct.unpack(f"<{len(raw) // 2}h", raw)
    frames = [samples[i:i + ch] * (2 // ch) for i in range(0, len(samples), ch)]
    n_out = min(int(len(frames) * rate / in_rate), int(max_seconds * rate))
    out = bytearray()
    for i in range(n_out):
        t = i * in_rate / rate
        a = int(t)
        b, f = min(a + 1, len(frames) - 1), t - a
        for c in range(2):
            out += struct.pack("<h", round(frames[a][c] * (1 - f) + frames[b][c] * f))
    with wave.open(str(dst), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(bytes(out))


def main(argv):
    if len(argv) == 4 and argv[1] == "--sound":
        stereo_sound(argv[2], argv[3])
        print(f"wrote {argv[3]}")
        return 0
    if len(argv) < 3:
        sys.exit(__doc__)
    scene = build_scene(argv[1])
    if "--gltf" in argv:
        Path(argv[argv.index("--gltf") + 1]).write_text(json.dumps(scene))
    data = convert(scene)
    if len(data) > MAX_CGFX:
        sys.exit(f"banner CGFX is {len(data)} bytes; the HOME Menu limit is {MAX_CGFX}")
    Path(argv[2]).write_bytes(data)
    print(f"wrote {argv[2]} ({len(data)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
