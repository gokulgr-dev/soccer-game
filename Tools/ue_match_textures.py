"""P3: real ball and stadium textures (SEN-123, SEN-120), replacing the P1 stand-ins.

Run inside the full Unreal Editor (not -run=pythonscript, it crashes):
  UnrealEditor.exe SoccerGame.uproject -ExecCmds="py C:/.../Tools/ue_match_textures.py" -unattended -windowed
Wait for Saved/P3TexturesReport.txt to say BUILD_OK. P3_QUIT=1 quits the editor when done.

Needs Saved/P3Source/concrete_floor_02_{diff,rough}_2k.jpg (Poly Haven, CC0).
Materials are rebuilt in place (same asset path) so the level and ASoccerBall keep their references.
Does not touch any level, mesh or C++.
"""
import math
import os
import random
import struct
import traceback
import zlib

import unreal

STADIUM_DIR = "/Game/Environments/Stadium"
TEX_DIR = STADIUM_DIR + "/Textures"
BALL_DIR = "/Game/Props/Ball"
SRC_DIR = os.path.join(unreal.Paths.project_saved_dir(), "P3Source")
REPORT_PATH = os.path.join(unreal.Paths.project_saved_dir(), "P3TexturesReport.txt")
LINES = []


def log(msg):
    text = "P3 " + str(msg)
    LINES.append(text)
    unreal.log(text)
    with open(REPORT_PATH, "w", encoding="utf-8") as handle:
        handle.write("\n".join(LINES) + "\n")


def fail(msg):
    log("ERROR " + msg)
    raise RuntimeError(msg)


def setp(obj, name, value):
    try:
        obj.set_editor_property(name, value)
    except Exception as exc:
        fail("set %s on %s failed: %s" % (name, obj, exc))


def write_png(path, width, height, rgb):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    stride = width * 3
    rows = [b"\x00" + bytes(rgb[y * stride:(y + 1) * stride]) for y in range(height)]
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(b"".join(rows), 6)) + chunk(b"IEND", b"")
    with open(path, "wb") as handle:
        handle.write(png)


def smoothstep(a, b, x):
    t = max(0.0, min(1.0, (x - a) / (b - a)))
    return t * t * (3.0 - 2.0 * t)


# ---------------------------------------------------------------- textures

def ball_centres():
    """12 pentagon centres (icosahedron vertices) then 20 hexagon centres (face centres)."""
    phi = (1.0 + math.sqrt(5.0)) / 2.0
    raw = []
    for i in (-1.0, 1.0):
        for j in (-1.0, 1.0):
            raw += [(0.0, i, j * phi), (i, j * phi, 0.0), (j * phi, 0.0, i)]

    def unit(v):
        n = math.sqrt(v[0] ** 2 + v[1] ** 2 + v[2] ** 2)
        return (v[0] / n, v[1] / n, v[2] / n)

    def near(a, b):  # icosahedron edge length is 2 for these raw vertices
        return abs(math.dist(a, b) - 2.0) < 1e-6

    faces = []
    for a in range(12):
        for b in range(a + 1, 12):
            for c in range(b + 1, 12):
                if near(raw[a], raw[b]) and near(raw[b], raw[c]) and near(raw[a], raw[c]):
                    faces.append(unit(tuple(raw[a][k] + raw[b][k] + raw[c][k] for k in range(3))))
    if len(faces) != 20:
        fail("icosahedron faces: %d" % len(faces))
    return [unit(v) for v in raw] + faces


def build_ball_textures(base_path, seam_path):
    """Truncated icosahedron: white hexagons, black pentagons, dark seams. The seam mask drives roughness."""
    width, height = 1024, 512
    centres = ball_centres()
    white, black, seam_col = (240, 240, 238), (18, 18, 20), (70, 70, 72)
    base = bytearray(width * height * 3)
    seam = bytearray(width * height * 3)
    for py in range(height):
        lat = (0.5 - (py + 0.5) / height) * math.pi
        cl, sl = math.cos(lat), math.sin(lat)
        for px in range(width):
            lon = ((px + 0.5) / width - 0.5) * 2.0 * math.pi
            d = (cl * math.sin(lon), sl, cl * math.cos(lon))
            best = second = -2.0
            best_i = 0
            for i, c in enumerate(centres):
                dot = d[0] * c[0] + d[1] * c[1] + d[2] * c[2]
                if dot > best:
                    second, best, best_i = best, dot, i
                elif dot > second:
                    second = dot
            edge = best - second  # 0 on a panel border
            line = 1.0 - smoothstep(0.004, 0.028, edge)  # soft seam, about 2 px wide at the equator
            panel = black if best_i < 12 else white
            color = [int(panel[k] + (seam_col[k] - panel[k]) * line) for k in range(3)]
            k = (py * width + px) * 3
            base[k:k + 3] = bytes(color)
            level = int(255 * line)
            seam[k:k + 3] = bytes((level, level, level))
    write_png(base_path, width, height, base)
    write_png(seam_path, width, height, seam)
    log("ball textures written")


def periodic_noise(size, period, rng):
    lattice = [[rng.random() for _ in range(period)] for _ in range(period)]
    scale = period / float(size)
    out = []
    for y in range(size):
        fy = y * scale
        y0 = int(fy)
        ty = fy - y0
        ty = ty * ty * (3 - 2 * ty)
        r0, r1 = lattice[y0 % period], lattice[(y0 + 1) % period]
        row = []
        for x in range(size):
            fx = x * scale
            x0 = int(fx)
            tx = fx - x0
            tx = tx * tx * (3 - 2 * tx)
            a = r0[x0 % period] + (r0[(x0 + 1) % period] - r0[x0 % period]) * tx
            b = r1[x0 % period] + (r1[(x0 + 1) % period] - r1[x0 % period]) * tx
            row.append(a + (b - a) * ty)
        out.append(row)
    return out


def build_grass_texture(path):
    """Tileable grass: patchy colour at 4 scales plus per-pixel blade grain. Mean ~ the old flat M_Ground (sRGB 68,84,56)."""
    size = 1024
    rng = random.Random(1204)
    layers = [(periodic_noise(size, p, rng), w) for p, w in ((4, 0.34), (16, 0.28), (64, 0.22), (256, 0.16))]
    dark, light = (40, 66, 30), (66, 98, 46)
    rgb = bytearray(size * size * 3)
    for y in range(size):
        for x in range(size):
            v = sum(layer[y][x] * w for layer, w in layers)
            v = max(0.0, min(1.0, (v - 0.5) * 1.1 + 0.5))
            grain = 0.9 + 0.2 * rng.random()
            k = (y * size + x) * 3
            rgb[k:k + 3] = bytes(int((dark[c] + (light[c] - dark[c]) * v) * grain) for c in range(3))
    write_png(path, size, size, rgb)
    log("grass texture written")


def build_steel_texture(path):
    """Tileable dark brushed steel for the floodlight poles and frames."""
    size = 256
    rng = random.Random(77)
    streak = periodic_noise(size, 64, rng)
    rgb = bytearray(size * size * 3)
    for y in range(size):
        for x in range(size):
            v = 0.5 + 0.5 * (streak[(y // 8) * 8 % size][x] - 0.5) + 0.08 * (rng.random() - 0.5)
            shade = int(40 + 26 * v)
            k = (y * size + x) * 3
            rgb[k:k + 3] = bytes((shade, shade + 1, shade + 4))
    write_png(path, size, size, rgb)
    log("steel texture written")


def import_texture(path, dest_dir, name, *, srgb, wrap):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", path)
    task.set_editor_property("destination_path", dest_dir)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = unreal.EditorAssetLibrary.load_asset(dest_dir + "/" + name)
    if not tex:
        fail("texture import failed: %s" % name)
    setp(tex, "srgb", srgb)
    mode = unreal.TextureAddress.TA_WRAP if wrap else unreal.TextureAddress.TA_CLAMP
    setp(tex, "address_x", mode)
    setp(tex, "address_y", mode)
    log("imported %s/%s" % (dest_dir, name))
    return tex


# ---------------------------------------------------------------- materials

MEL = unreal.MaterialEditingLibrary


def connect(src, dst, pin):
    # Pin names differ per node (Input vs "", RGB output vs ""): try the likely ones, then every name the node reports.
    outs = [""] + [str(n) for n in MEL.get_material_expression_output_names(src)]
    ins = [pin, ""] + [str(n) for n in MEL.get_material_expression_input_names(dst)]
    for out_pin in outs:
        for in_pin in ins:
            if MEL.connect_material_expressions(src, out_pin, dst, in_pin):
                return
    fail("connect %s -> %s.%s (outputs %s, inputs %s)" % (src.get_name(), dst.get_name(), pin, outs, ins))


def prop(expr, material_property):
    if not MEL.connect_material_property(expr, "", material_property):
        fail("connect property %s" % material_property)


def node(mat, cls, x=0, y=0):
    return MEL.create_material_expression(mat, cls, x, y)


def const(mat, value):
    expr = node(mat, unreal.MaterialExpressionConstant)
    setp(expr, "r", float(value))
    return expr


def binary(mat, cls, a, b, pins=("A", "B")):
    expr = node(mat, cls)
    connect(a, expr, pins[0])
    connect(b, expr, pins[1])
    return expr


def mask(mat, src, channels):
    expr = node(mat, unreal.MaterialExpressionComponentMask)
    for name in "rgba":
        setp(expr, name, name in channels)
    connect(src, expr, "Input")
    return expr


def reset_material(path):
    """Reuse an existing material in place (keeps references), or create it.

    Old nodes stay in the graph, unconnected: the new nodes take over the outputs and the old ones compile out.
    delete_all_material_expressions crashes the editor (!IsRooted() assert), so it is not used.
    """
    mat = unreal.EditorAssetLibrary.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if mat:
        return mat
    folder, name = path.rsplit("/", 1)
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    if not mat:
        fail("create material %s" % path)
    return mat


def sample(mat, texture, coords=None, linear=False):
    expr = node(mat, unreal.MaterialExpressionTextureSample)
    setp(expr, "texture", texture)
    if linear:
        setp(expr, "sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    if coords is not None:
        connect(coords, expr, "Coordinates")
    return expr


def triplanar(mat, texture, tile_cm, linear=False):
    """World-aligned projection blended by surface normal: no UVs needed on the stand/pole meshes."""
    world = node(mat, unreal.MaterialExpressionWorldPosition)
    size = const(mat, tile_cm)
    samples = {}
    for key, ch in (("xy", "rg"), ("xz", "rb"), ("yz", "gb")):
        uv = binary(mat, unreal.MaterialExpressionDivide, mask(mat, world, ch), size)
        samples[key] = sample(mat, texture, uv, linear)
    weights = binary(mat, unreal.MaterialExpressionPower, _abs(mat, node(mat, unreal.MaterialExpressionVertexNormalWS)), const(mat, 4.0), ("Base", "Exponent"))
    ones = node(mat, unreal.MaterialExpressionConstant3Vector)
    setp(ones, "constant", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    total = binary(mat, unreal.MaterialExpressionDotProduct, weights, ones)
    norm = binary(mat, unreal.MaterialExpressionDivide, weights, total)
    out = None
    for key, ch in (("yz", "r"), ("xz", "g"), ("xy", "b")):
        term = binary(mat, unreal.MaterialExpressionMultiply, samples[key], mask(mat, norm, ch))
        out = term if out is None else binary(mat, unreal.MaterialExpressionAdd, out, term)
    return out


def _abs(mat, src):
    expr = node(mat, unreal.MaterialExpressionAbs)
    connect(src, expr, "Input")
    return expr


def build_ball(base_tex, seam_tex):
    mat = reset_material(BALL_DIR + "/M_Ball")
    base = sample(mat, base_tex)
    prop(base, unreal.MaterialProperty.MP_BASE_COLOR)
    seam = sample(mat, seam_tex, linear=True)
    seam_r = mask(mat, seam, "r")
    # smooth leather on the panels, rougher in the stitched seams
    rough = node(mat, unreal.MaterialExpressionLinearInterpolate)
    connect(const(mat, 0.36), rough, "A")
    connect(const(mat, 0.78), rough, "B")
    connect(seam_r, rough, "Alpha")
    prop(rough, unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.recompile_material(mat)
    MEL.layout_material_expressions(mat)
    return mat


def build_concrete(diff, rough_tex):
    mat = reset_material(STADIUM_DIR + "/M_Concrete")
    # the Poly Haven slab is tan: pull it toward stadium grey so the stands don't read as wood
    grey = node(mat, unreal.MaterialExpressionDesaturation)
    connect(triplanar(mat, diff, 400.0), grey, "Input")
    connect(const(mat, 1.0), grey, "Fraction")
    prop(binary(mat, unreal.MaterialExpressionMultiply, grey, const(mat, 0.8)), unreal.MaterialProperty.MP_BASE_COLOR)
    prop(mask(mat, triplanar(mat, rough_tex, 400.0, linear=True), "r"), unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.recompile_material(mat)
    MEL.layout_material_expressions(mat)


def build_ground(grass):
    mat = reset_material(STADIUM_DIR + "/M_Ground")
    world = node(mat, unreal.MaterialExpressionWorldPosition)
    uv = binary(mat, unreal.MaterialExpressionDivide, mask(mat, world, "rg"), const(mat, 2400.0))
    prop(sample(mat, grass, uv), unreal.MaterialProperty.MP_BASE_COLOR)
    prop(const(mat, 0.95), unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.recompile_material(mat)
    MEL.layout_material_expressions(mat)


def build_floodlight(steel):
    mat = reset_material(STADIUM_DIR + "/M_Floodlight")
    prop(triplanar(mat, steel, 150.0), unreal.MaterialProperty.MP_BASE_COLOR)
    prop(const(mat, 0.42), unreal.MaterialProperty.MP_ROUGHNESS)
    prop(const(mat, 0.8), unreal.MaterialProperty.MP_METALLIC)
    MEL.recompile_material(mat)
    MEL.layout_material_expressions(mat)


# ---------------------------------------------------------------- main

def validate(paths):
    for path in paths:
        if not unreal.EditorAssetLibrary.does_asset_exist(path):
            fail("missing after build: " + path)
    ball = unreal.EditorAssetLibrary.load_asset(BALL_DIR + "/MI_Ball")
    parent = ball.get_editor_property("parent") if ball else None
    if not parent or "M_Ball" not in parent.get_path_name():
        fail("MI_Ball no longer points at M_Ball")
    for name in ("M_Concrete", "M_Ground", "M_Floodlight"):
        mat = unreal.EditorAssetLibrary.load_asset(STADIUM_DIR + "/" + name)
        if len(MEL.get_used_textures(mat)) == 0:
            fail(name + " has no texture")
    log("validate ok")


def main():
    for name in ("concrete_floor_02_diff_2k.jpg", "concrete_floor_02_rough_2k.jpg"):
        if not os.path.exists(os.path.join(SRC_DIR, name)):
            fail("missing download " + name)
    ball_png = os.path.join(SRC_DIR, "T_Ball_Panels.png")
    seam_png = os.path.join(SRC_DIR, "T_Ball_Seams.png")
    grass_png = os.path.join(SRC_DIR, "T_Grass_Albedo.png")
    steel_png = os.path.join(SRC_DIR, "T_Floodlight_Steel.png")
    build_ball_textures(ball_png, seam_png)
    build_grass_texture(grass_png)
    build_steel_texture(steel_png)

    ball_tex = import_texture(ball_png, BALL_DIR, "T_Ball_Panels", srgb=True, wrap=True)
    seam_tex = import_texture(seam_png, BALL_DIR, "T_Ball_Seams", srgb=False, wrap=True)
    grass = import_texture(grass_png, TEX_DIR, "T_Grass_Albedo", srgb=True, wrap=True)
    steel = import_texture(steel_png, TEX_DIR, "T_Floodlight_Steel", srgb=True, wrap=True)
    diff = import_texture(os.path.join(SRC_DIR, "concrete_floor_02_diff_2k.jpg"), TEX_DIR, "T_Concrete_Albedo", srgb=True, wrap=True)
    rough = import_texture(os.path.join(SRC_DIR, "concrete_floor_02_rough_2k.jpg"), TEX_DIR, "T_Concrete_Roughness", srgb=False, wrap=True)

    build_ball(ball_tex, seam_tex)
    build_concrete(diff, rough)
    build_ground(grass)
    build_floodlight(steel)

    paths = [BALL_DIR + "/T_Ball_Panels", BALL_DIR + "/T_Ball_Seams", BALL_DIR + "/M_Ball",
             TEX_DIR + "/T_Grass_Albedo", TEX_DIR + "/T_Floodlight_Steel", TEX_DIR + "/T_Concrete_Albedo",
             TEX_DIR + "/T_Concrete_Roughness", STADIUM_DIR + "/M_Concrete", STADIUM_DIR + "/M_Ground",
             STADIUM_DIR + "/M_Floodlight"]
    validate(paths)
    for path in paths:
        if not unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False):
            fail("save failed (read-only? git lfs lock it): " + path)
    log("BUILD_OK")


if __name__ == "__main__":
    try:
        main()
    except Exception:
        log(traceback.format_exc())
    if os.environ.get("P3_QUIT") == "1":
        unreal.SystemLibrary.execute_console_command(unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world(), "QUIT_EDITOR")
