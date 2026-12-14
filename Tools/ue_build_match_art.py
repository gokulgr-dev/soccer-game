"""P1: pitch, goals, stands, ball mesh, and afternoon lighting in L_Match_Art only.

Run inside the Unreal Editor (Python remote execution or -run=pythonscript).
Does not save L_Match, Showcase, or Test_SH04, and does not touch C++ or Config.
"""
import math
import os
import random
import struct
import traceback
import zlib

import unreal

ART_LEVEL = "/Game/Maps/L_Match_Art"
PITCH_DIR = "/Game/Environments/Pitch"
STADIUM_DIR = "/Game/Environments/Stadium"
BALL_DIR = "/Game/Props/Ball"

# Arcade pitch (60% of FIFA length), centimetres. Length along X, centred on the origin. Surface at Z = 0.
PITCH_LEN = 6200.0
PITCH_WID = 3900.0
PITCH_THICK = 10.0
LINE_HALF = 6.0  # 12 cm lines
GOAL_X = 3100.0
GOAL_INNER_W = 732.0
GOAL_INNER_H = 244.0
POST = 12.0
# The ball assets are loaded by the game code (ASoccerBall), so the editor can not delete them; they only change when BALL_RADIUS does.
KEEP_BALL = os.environ.get("P1_REBUILD_BALL") != "1"
NET_DEPTH = 200.0  # how far the net runs behind the goal line
NET_STRAND = 1.6
NET_SPACING = 15.0
BALL_RADIUS = 25.0  # 50 cm diameter: arcade ball, reads at broadcast distance
GROUND_SIZE = 1000000.0  # 10 km, so the ground edge sits below the horizon from every seat (SEN-140 #1)
PITCH_TEX_W, PITCH_TEX_H = 4096, 2048  # power of two, so the pitch texture gets mips (SEN-140 #4)
SUN_LUX = 10.0
EXPOSURE_EV100 = 2.5  # fixed exposure for SUN_LUX; the project has r.DefaultFeature.AutoExposure=False
LAMP_EMISSIVE = 2.0  # daytime floodlights: a faint glow, not a light source (SEN-140 #2)

REPORT_PATH = os.path.join(unreal.Paths.project_saved_dir(), "P1BuildReport.txt")
SRC_DIR = os.path.join(unreal.Paths.project_saved_dir(), "P1Source")

LINES = []


def log(msg):
    text = "P1 " + str(msg)
    LINES.append(text)
    unreal.log(text)
    try:
        with open(REPORT_PATH, "w", encoding="utf-8") as handle:
            handle.write("\n".join(LINES) + "\n")
    except OSError:
        pass


def fail(msg):
    log("ERROR " + msg)
    raise RuntimeError(msg)


def setp(obj, name, value):
    attempts = [name]
    if name.startswith("b_"):
        attempts.append(name[2:])
    if name.startswith("b"):
        attempts.append(name[1:])
    last = None
    for attempt in attempts:
        try:
            obj.set_editor_property(attempt, value)
            return attempt
        except Exception as exc:
            last = exc
    fail("set %s on %s failed: %s" % (name, obj, last))


def editor_world():
    return unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()


def assert_art_level():
    world = editor_world()
    path = world.get_path_name() if world else ""
    if "L_Match_Art" not in path:
        fail("refusing to save, current world is %s" % path)
    if path.endswith("/L_Match.L_Match") or ".L_Match:" in path:
        fail("refusing to touch L_Match (%s)" % path)
    return path


def write_png(path, width, height, rgb):
    def chunk(tag, data):
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    stride = width * 3
    rows = [b"\x00" + rgb[y * stride:(y + 1) * stride] for y in range(height)]
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(b"".join(rows), 6)) + chunk(b"IEND", b"")
    with open(path, "wb") as handle:
        handle.write(png)


def fill_row(rgb, width, y, color):
    rgb[y * width * 3:(y + 1) * width * 3] = color * width


def paint_rect(rgb, width, height, x0, y0, x1, y1, color, sx, sy):
    px0 = max(0, int(math.floor((min(x0, x1) + PITCH_LEN * 0.5) / sx)))
    px1 = min(width, int(math.ceil((max(x0, x1) + PITCH_LEN * 0.5) / sx)))
    py0 = max(0, int(math.floor((min(y0, y1) + PITCH_WID * 0.5) / sy)))
    py1 = min(height, int(math.ceil((max(y0, y1) + PITCH_WID * 0.5) / sy)))
    row_span = (px1 - px0) * 3
    if row_span <= 0:
        return
    stamp = color * (px1 - px0)
    for py in range(py0, py1):
        start = (py * width + px0) * 3
        rgb[start:start + row_span] = stamp


def paint_circle(rgb, width, height, cx, cy, radius, color, sx, sy, filled=False, accept=None):
    reach = radius + LINE_HALF
    px0 = max(0, int(math.floor((cx - reach + PITCH_LEN * 0.5) / sx)))
    px1 = min(width, int(math.ceil((cx + reach + PITCH_LEN * 0.5) / sx)))
    py0 = max(0, int(math.floor((cy - reach + PITCH_WID * 0.5) / sy)))
    py1 = min(height, int(math.ceil((cy + reach + PITCH_WID * 0.5) / sy)))
    for py in range(py0, py1):
        wy = (py + 0.5) * sy - PITCH_WID * 0.5
        row = py * width * 3
        for px in range(px0, px1):
            wx = (px + 0.5) * sx - PITCH_LEN * 0.5
            if accept is not None and not accept(wx, wy):
                continue
            dist = math.hypot(wx - cx, wy - cy)
            if filled:
                hit = dist <= radius
            else:
                hit = abs(dist - radius) <= LINE_HALF
            if hit:
                i = row + px * 3
                rgb[i:i + 3] = color


class NoiseLayer(object):
    """Smooth value noise in 0..1 over a width x height texture; cell_x/cell_y are the lattice spacing in texels."""

    def __init__(self, width, height, cell_x, cell_y, seed):
        rnd = random.Random(seed)
        self.cell_y = cell_y
        gw = int(width / cell_x) + 2
        gh = int(height / cell_y) + 2
        self.lattice = [[rnd.random() for _ in range(gw + 1)] for _ in range(gh + 1)]
        self.ix = []
        self.fx = []
        for px in range(width):
            g = px / cell_x
            i = int(g)
            f = g - i
            self.ix.append(i)
            self.fx.append(f * f * (3.0 - 2.0 * f))

    def row(self, py):
        g = py / self.cell_y
        iy = int(g)
        f = g - iy
        f = f * f * (3.0 - 2.0 * f)
        a = self.lattice[iy]
        b = self.lattice[iy + 1]
        mixed = [a[k] * (1.0 - f) + b[k] * f for k in range(len(a))]
        return [mixed[i] * (1.0 - t) + mixed[i + 1] * t for i, t in zip(self.ix, self.fx)]


def build_pitch_texture(path):
    # About 2.6 x 3.3 cm per texel, so 12 cm lines cover at least three texels.
    width, height = PITCH_TEX_W, PITCH_TEX_H
    sx = PITCH_LEN / width
    sy = PITCH_WID / height
    grass_a = bytes((28, 92, 36))
    grass_b = bytes((46, 122, 52))
    white = bytes((236, 236, 228))
    rgb = bytearray(width * height * 3)
    # Grass detail so the pitch isn't flat bands: patches (~4 m), blade streaks along the mowing direction (~1.4 m x 6 cm)
    # and fine grain, each a smooth value noise multiplied onto the stripe colour.
    layers = [NoiseLayer(width, height, 300.0, 300.0, 11), NoiseLayer(width, height, 90.0, 3.0, 23), NoiseLayer(width, height, 1.6, 1.6, 37)]
    weights = (0.20, 0.16, 0.12)
    for py in range(height):
        wy = (py + 0.5) * sy - PITCH_WID * 0.5
        stripe = int(math.floor((wy + PITCH_WID * 0.5) / 300.0)) % 2
        base = grass_b if stripe else grass_a
        rows = [layer.row(py) for layer in layers]
        out = bytearray(width * 3)
        for px in range(width):
            f = 1.0 + weights[0] * (rows[0][px] - 0.5) + weights[1] * (rows[1][px] - 0.5) + weights[2] * (rows[2][px] - 0.5)
            i = px * 3
            out[i] = min(255, int(base[0] * f))
            out[i + 1] = min(255, int(base[1] * f))
            out[i + 2] = min(255, int(base[2] * f))
        rgb[py * width * 3:(py + 1) * width * 3] = out

    def hline(y, x0, x1):
        paint_rect(rgb, width, height, x0, y - LINE_HALF, x1, y + LINE_HALF, white, sx, sy)

    def vline(x, y0, y1):
        paint_rect(rgb, width, height, x - LINE_HALF, y0, x + LINE_HALF, y1, white, sx, sy)

    hline(PITCH_WID * 0.5, -GOAL_X, GOAL_X)
    hline(-PITCH_WID * 0.5, -GOAL_X, GOAL_X)
    vline(GOAL_X, -PITCH_WID * 0.5, PITCH_WID * 0.5)
    vline(-GOAL_X, -PITCH_WID * 0.5, PITCH_WID * 0.5)
    vline(0.0, -PITCH_WID * 0.5, PITCH_WID * 0.5)

    pen_y = 1150.0
    pen_x = GOAL_X - 1000.0
    goal_y = 560.0
    goal_d = GOAL_X - 420.0
    for sign in (-1.0, 1.0):
        vline(sign * pen_x, -pen_y, pen_y)
        hline(pen_y, sign * pen_x, sign * GOAL_X)
        hline(-pen_y, sign * pen_x, sign * GOAL_X)
        vline(sign * goal_d, -goal_y, goal_y)
        hline(goal_y, sign * goal_d, sign * GOAL_X)
        hline(-goal_y, sign * goal_d, sign * GOAL_X)

    paint_circle(rgb, width, height, 0.0, 0.0, 600.0, white, sx, sy, filled=False)
    paint_circle(rgb, width, height, 0.0, 0.0, 11.0, white, sx, sy, filled=True)
    paint_circle(rgb, width, height, -(GOAL_X - 700.0), 0.0, 11.0, white, sx, sy, filled=True)
    paint_circle(rgb, width, height, GOAL_X - 700.0, 0.0, 11.0, white, sx, sy, filled=True)
    paint_circle(
        rgb, width, height, -(GOAL_X - 700.0), 0.0, 600.0, white, sx, sy, filled=False,
        accept=lambda x, y: x > -pen_x,
    )
    paint_circle(
        rgb, width, height, GOAL_X - 700.0, 0.0, 600.0, white, sx, sy, filled=False,
        accept=lambda x, y: x < pen_x,
    )
    corners = ((GOAL_X, PITCH_WID * 0.5), (GOAL_X, -PITCH_WID * 0.5), (-GOAL_X, PITCH_WID * 0.5), (-GOAL_X, -PITCH_WID * 0.5))
    for cx, cy in corners:
        paint_circle(
            rgb, width, height, cx, cy, 100.0, white, sx, sy, filled=False,
            accept=lambda x, y, cx=cx, cy=cy: abs(x) <= GOAL_X + 1.0 and abs(y) <= PITCH_WID * 0.5 + 1.0 and abs(x) < abs(cx) + 0.1 and abs(y) < abs(cy) + 0.1,
        )
    write_png(path, width, height, rgb)
    log("pitch texture %dx%d -> %s" % (width, height, path))


def build_ball_texture(path):
    width, height = 1024, 512
    phi = (1.0 + math.sqrt(5.0)) / 2.0
    raw = []
    for i in (-1.0, 1.0):
        for j in (-1.0, 1.0):
            raw.append((0.0, i, j * phi))
            raw.append((i, j * phi, 0.0))
            raw.append((j * phi, 0.0, i))
    verts = []
    for v in raw:
        length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
        verts.append((v[0] / length, v[1] / length, v[2] / length))
    radius = 0.38
    white = (244, 244, 242)
    black = (16, 16, 18)
    rgb = bytearray(width * height * 3)
    for py in range(height):
        lat = (0.5 - (py + 0.5) / height) * math.pi
        cos_lat = math.cos(lat)
        sin_lat = math.sin(lat)
        row = py * width * 3
        for px in range(width):
            lon = ((px + 0.5) / width - 0.5) * (math.pi * 2.0)
            direction = (cos_lat * math.sin(lon), sin_lat, cos_lat * math.cos(lon))
            dark = False
            for vert in verts:
                dot = direction[0] * vert[0] + direction[1] * vert[1] + direction[2] * vert[2]
                dot = max(-1.0, min(1.0, dot))
                if math.acos(dot) <= radius:
                    dark = True
                    break
            color = black if dark else white
            i = row + px * 3
            rgb[i:i + 3] = bytes(color)
    write_png(path, width, height, rgb)
    log("ball texture -> %s" % path)


def import_texture(png_path, dest_dir, asset_name):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", png_path)
    task.set_editor_property("destination_path", dest_dir)
    task.set_editor_property("destination_name", asset_name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    asset_path = dest_dir + "/" + asset_name
    tex = unreal.EditorAssetLibrary.load_asset(asset_path)
    if not tex:
        paths = list(task.get_editor_property("imported_object_paths"))
        fail("texture import failed for %s paths=%s" % (asset_path, paths))
    setp(tex, "srgb", True)
    setp(tex, "address_x", unreal.TextureAddress.TA_CLAMP)
    setp(tex, "address_y", unreal.TextureAddress.TA_CLAMP)
    setp(tex, "mip_gen_settings", unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP)
    log("imported %s" % asset_path)
    return tex


def delete_if_present(path):
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        if not unreal.EditorAssetLibrary.delete_asset(path):
            fail("could not delete existing asset %s" % path)
        log("deleted previous %s" % path)


def connect(src, src_pin, dst, pins):
    discovered = []
    outputs = [src_pin]
    try:
        discovered = [str(name) for name in unreal.MaterialEditingLibrary.get_material_expression_input_names(dst)]
    except Exception as exc:
        log("input names: %s" % exc)
    if not src_pin:
        try:
            for name in unreal.MaterialEditingLibrary.get_material_expression_output_names(src):
                text = str(name)
                if text not in outputs:
                    outputs.append(text)
        except Exception as exc:
            log("output names: %s" % exc)
    ordered = []
    for pin in list(pins) + discovered:
        if pin not in ordered:
            ordered.append(pin)
    for out_pin in outputs:
        for pin in ordered:
            try:
                if unreal.MaterialEditingLibrary.connect_material_expressions(src, out_pin, dst, pin):
                    log("connected %s.%s -> %s.%s" % (src.get_name(), out_pin or "out", dst.get_name(), pin))
                    return pin
            except Exception as exc:
                log("connect attempt %s -> %s: %s" % (out_pin, pin, exc))
    fail("could not connect %s -> %s outputs %s inputs %s" % (src.get_name(), dst.get_name(), outputs, ordered))


def connect_property(expr, prop):
    if not unreal.MaterialEditingLibrary.connect_material_property(expr, "", prop):
        fail("could not connect %s to %s" % (expr.get_name(), prop))


def make_material(name, folder):
    asset_path = folder + "/" + name
    delete_if_present(asset_path)
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    if not mat:
        fail("create material %s" % asset_path)
    return mat


def make_instance(name, folder, parent):
    asset_path = folder + "/" + name
    delete_if_present(asset_path)
    factory = unreal.MaterialInstanceConstantFactoryNew()
    mi = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.MaterialInstanceConstant, factory)
    if not mi:
        fail("create material instance %s" % asset_path)
    try:
        unreal.MaterialEditingLibrary.set_material_instance_parent(mi, parent)
    except Exception:
        setp(mi, "parent", parent)
    try:
        unreal.MaterialEditingLibrary.update_material_instance(mi)
    except Exception as exc:
        log("update instance %s: %s" % (name, exc))
    return mi


def const_expr(mat, value, x, y):
    expr = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionConstant, x, y)
    setp(expr, "r", float(value))
    return expr


def color_expr(mat, color, x, y):
    expr = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, x, y)
    setp(expr, "constant", unreal.LinearColor(color[0], color[1], color[2], 1.0))
    return expr


def finish_material(mat):
    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.MaterialEditingLibrary.layout_material_expressions(mat)


def make_constant_material(name, folder, color, roughness, *, translucent=False, emissive=None, emissive_scale=40.0, two_sided=False):
    mat = make_material(name, folder)
    if translucent:
        setp(mat, "blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        setp(mat, "two_sided", True)
    if two_sided:
        setp(mat, "two_sided", True)
    base = color_expr(mat, color, -300, 0)
    connect_property(base, unreal.MaterialProperty.MP_BASE_COLOR)
    rough = const_expr(mat, roughness, -300, 180)
    connect_property(rough, unreal.MaterialProperty.MP_ROUGHNESS)
    if translucent:
        opacity = const_expr(mat, 0.45, -300, 320)
        connect_property(opacity, unreal.MaterialProperty.MP_OPACITY)
    if emissive is not None:
        emit_color = color_expr(mat, emissive, -500, 360)
        scale = const_expr(mat, emissive_scale, -500, 520)
        mul = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, 420)
        connect(emit_color, "", mul, ["A"])
        connect(scale, "", mul, ["B"])
        connect_property(mul, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish_material(mat)
    return mat


def make_pitch_material(texture):
    mat = make_material("M_Pitch", PITCH_DIR)
    sample = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -250, 0)
    setp(sample, "texture", texture)
    world = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1400, 0)
    mask = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1150, 0)
    setp(mask, "r", True)
    setp(mask, "g", True)
    setp(mask, "b", False)
    setp(mask, "a", False)
    connect(world, "", mask, ["Input", ""])
    offset = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -1150, 220)
    setp(offset, "r", PITCH_LEN * 0.5)
    setp(offset, "g", PITCH_WID * 0.5)
    add = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionAdd, -900, 80)
    connect(mask, "", add, ["A"])
    connect(offset, "", add, ["B"])
    size = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -900, 320)
    setp(size, "r", PITCH_LEN)
    setp(size, "g", PITCH_WID)
    div = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionDivide, -600, 80)
    connect(add, "", div, ["A"])
    connect(size, "", div, ["B"])
    connect(div, "", sample, ["Coordinates"])
    connect_property(sample, unreal.MaterialProperty.MP_BASE_COLOR)
    rough = const_expr(mat, 0.62, -250, 280)
    connect_property(rough, unreal.MaterialProperty.MP_ROUGHNESS)
    spec = const_expr(mat, 0.12, -250, 420)
    connect_property(spec, unreal.MaterialProperty.MP_SPECULAR)
    finish_material(mat)
    return mat


def make_ball_material(texture):
    mat = make_material("M_Ball", BALL_DIR)
    sample = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -300, 0)
    setp(sample, "texture", texture)
    connect_property(sample, unreal.MaterialProperty.MP_BASE_COLOR)
    rough = const_expr(mat, 0.42, -300, 220)
    connect_property(rough, unreal.MaterialProperty.MP_ROUGHNESS)
    finish_material(mat)
    return mat


def xform(location, yaw=0.0):
    transform = unreal.Transform()
    transform.translation = unreal.Vector(location[0], location[1], location[2])
    rotator = unreal.Rotator(pitch=0.0, yaw=yaw, roll=0.0)
    try:
        quat = rotator.quaternion()
    except Exception:
        quat = unreal.MathLibrary.conv_rotator_to_quaternion(rotator)
    transform.rotation = quat
    transform.scale3d = unreal.Vector(1.0, 1.0, 1.0)
    return transform


def new_mesh():
    return unreal.DynamicMesh()


def primitive_options():
    return unreal.GeometryScriptPrimitiveOptions()


def origin_mode(name):
    enum = unreal.GeometryScriptPrimitiveOriginMode
    for candidate in (name, name.upper(), name.capitalize()):
        if hasattr(enum, candidate):
            return getattr(enum, candidate)
    fail("origin mode %s not in %s" % (name, [value for value in dir(enum) if value[0] != "_"]))


def trace_flag(name):
    enum = unreal.CollisionTraceFlag
    folded = name.replace("CTF_", "")
    # "UseComplexAsSimple" -> "USE_COMPLEX_AS_SIMPLE", the Python enum spelling. No fallback to another flag: an
    # unknown name must fail, not quietly pick the opposite setting (SEN-106: that made the pitch walk-through).
    snake = "".join("_" + c if c.isupper() and i else c for i, c in enumerate(folded)).upper()
    candidates = (name, name.upper(), "CTF_" + snake, snake)
    for candidate in candidates:
        if hasattr(enum, candidate):
            return getattr(enum, candidate)
    fail("collision flag %s not in %s" % (name, [value for value in dir(enum) if value[0] != "_"]))


def append_box(mesh, location, size, yaw=0.0, origin="Center"):
    unreal.GeometryScript_Primitives.append_box(
        mesh,
        primitive_options(),
        xform(location, yaw),
        float(size[0]),
        float(size[1]),
        float(size[2]),
        0,
        0,
        0,
        origin_mode(origin),
    )
    return mesh


def create_static_mesh(mesh, asset_path, enable_collision):
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        delete_if_present(asset_path)
    options = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    setp(options, "enable_recompute_normals", True)
    setp(options, "enable_recompute_tangents", True)
    setp(options, "enable_nanite", False)
    setp(options, "enable_collision", enable_collision)
    result = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(mesh, asset_path, options)
    static_mesh = result[0] if isinstance(result, tuple) else result
    if not static_mesh:
        fail("static mesh create failed for %s (%s)" % (asset_path, result))
    log("mesh %s" % asset_path)
    return static_mesh


def assign_material(static_mesh, material):
    static_mesh.set_material(0, material)


def set_trace_flag(static_mesh, flag):
    body = static_mesh.get_editor_property("body_setup")
    setp(body, "collision_trace_flag", flag)
    return body


def build_goal_mesh():
    mesh = new_mesh()
    post_h = GOAL_INNER_H + POST
    post_center_z = post_h * 0.5
    bar_center_z = GOAL_INNER_H + POST * 0.5
    post_y = GOAL_INNER_W * 0.5 + POST * 0.5
    bar_len = GOAL_INNER_W + POST * 2.0
    pieces = [
        ((-POST * 0.5, -post_y, post_center_z), (POST, POST, post_h)),
        ((-POST * 0.5, post_y, post_center_z), (POST, POST, post_h)),
        ((-POST * 0.5, 0.0, bar_center_z), (POST, bar_len, POST)),
    ]
    for location, size in pieces:
        append_box(mesh, location, size)
    static_mesh = create_static_mesh(mesh, STADIUM_DIR + "/SM_Goal", False)
    simple_ok = False
    try:
        write_goal_boxes(static_mesh, pieces)
        set_trace_flag(static_mesh, trace_flag("CTF_UseSimpleAsComplex"))
        stored = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem).get_simple_collision_count(static_mesh)
        log("SM_Goal simple collision count: %s" % stored)
        simple_ok = stored >= 3
    except Exception as exc:
        log("simple goal collision failed: %s" % exc)
    if not simple_ok:
        # Triangle collision follows the posts and crossbar, so the mouth stays open.
        set_trace_flag(static_mesh, trace_flag("CTF_UseComplexAsSimple"))
        log("SM_Goal collision is complex-as-simple on the frame triangles")
    return static_mesh


def build_net_strands(mesh):
    """A box of thin strands behind the goal line (goal-local frame: depth runs toward -X), so the goal has a visible net with depth."""
    depth, width, height = NET_DEPTH, GOAL_INNER_W, GOAL_INNER_H
    s = NET_STRAND

    def steps(lo, hi):
        n = max(1, int(round((hi - lo) / NET_SPACING)))
        return [lo + (hi - lo) * i / n for i in range(n + 1)]

    ys = steps(-width * 0.5, width * 0.5)
    zs = steps(0.0, height)
    xs = steps(-depth, -POST)
    x_mid = -(depth + POST) * 0.5
    x_len = depth - POST
    for y in ys:  # back panel verticals, top panel strands along X
        append_box(mesh, (-depth, y, height * 0.5), (s, s, height))
        append_box(mesh, (x_mid, y, height), (x_len, s, s))
    for z in zs:  # back panel horizontals
        append_box(mesh, (-depth, 0.0, z), (s, width, s))
    for x in xs:  # top panel strands along Y
        append_box(mesh, (x, 0.0, height), (s, width, s))
    for side in (-1.0, 1.0):
        y = side * width * 0.5
        for x in xs:
            append_box(mesh, (x, y, height * 0.5), (s, s, height))
        for z in zs:
            append_box(mesh, (x_mid, y, z), (x_len, s, s))


def write_goal_boxes(static_mesh, pieces):
    body = static_mesh.get_editor_property("body_setup")
    agg = body.get_editor_property("agg_geom")
    boxes = []
    for location, size in pieces:
        box = unreal.KBoxElem()
        setp(box, "center", unreal.Vector(location[0], location[1], location[2]))
        setp(box, "x", float(size[0]))
        setp(box, "y", float(size[1]))
        setp(box, "z", float(size[2]))
        boxes.append(box)
    setp(agg, "box_elems", boxes)
    setp(body, "agg_geom", agg)


def build_primitive_mesh(asset_path, kind):
    mesh = new_mesh()
    if kind == "pitch":
        append_box(mesh, (0.0, 0.0, 0.0), (PITCH_LEN, PITCH_WID, PITCH_THICK))
    elif kind == "ground":
        append_box(mesh, (0.0, 0.0, 0.0), (GROUND_SIZE, GROUND_SIZE, 40.0))
    elif kind == "stand":
        append_box(mesh, (0.0, 0.0, 0.0), (200.0, 80.0, 50.0), origin="Base")
    elif kind == "net":
        build_net_strands(mesh)
    elif kind == "lamp":
        append_box(mesh, (0.0, 0.0, 0.0), (20.0, 70.0, 24.0))
    elif kind == "ball":
        unreal.GeometryScript_Primitives.append_sphere_lat_long(
            mesh,
            primitive_options(),
            xform((0.0, 0.0, 0.0)),
            BALL_RADIUS,
            24,
            32,
            origin_mode("Center"),
        )
    elif kind == "floodlight":
        unreal.GeometryScript_Primitives.append_cylinder(
            mesh,
            primitive_options(),
            xform((0.0, 0.0, 0.0)),
            18.0,
            2200.0,
            10,
            1,
            True,
            origin_mode("Base"),
        )
        append_box(mesh, (70.0, 0.0, 2218.0), (160.0, 70.0, 36.0))
    else:
        fail("unknown mesh kind " + kind)
    collide = kind not in ("net", "lamp")
    static_mesh = create_static_mesh(mesh, asset_path, collide)
    if collide and kind != "ball":
        # GeometryScript makes triangle collision only. Character sweeps and physics bodies collide with simple shapes,
        # so without this players and the ball fall through the pitch (SEN-106). The ball mesh is simulated, which
        # complex-as-simple can't do: it needs a sphere when it replaces the engine sphere.
        set_trace_flag(static_mesh, trace_flag("CTF_UseComplexAsSimple"))
    return static_mesh


def spawn(cls, location, rotation=(0.0, 0.0, 0.0), label=""):
    loc = unreal.Vector(float(location[0]), float(location[1]), float(location[2]))
    rot = unreal.Rotator(pitch=float(rotation[0]), yaw=float(rotation[1]), roll=float(rotation[2]))
    actor = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_class(
        actor_class=cls,
        location=loc,
        rotation=rot,
    )
    if not actor:
        fail("failed to spawn %s" % cls)
    actor.set_actor_location(loc, False, True)
    actor.set_actor_rotation(rot, True)
    if label:
        actor.set_actor_label(label)
    placed = actor.get_actor_location()
    log("spawned %s at (%.1f, %.1f, %.1f)" % (label or cls, placed.x, placed.y, placed.z))
    return actor


def clear_art_level():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if les.is_in_play_in_editor():
        les.editor_request_end_play()
    dirty = unreal.EditorLoadingAndSavingUtils.get_dirty_map_packages()
    for package in dirty:
        name = package.get_name()
        log("dirty map package: " + name)
        if name.endswith("/L_Match") or name.endswith("/Showcase") or name.endswith("/Test_SH04"):
            fail("refusing to continue while %s is dirty" % name)
    world = editor_world()
    # Reloading the open level can't GC the old world if Python still holds its actors: a fatal editor crash.
    if not (world and world.get_path_name().startswith(ART_LEVEL + ".")):
        if not les.load_level(ART_LEVEL):
            fail("load_level failed for " + ART_LEVEL)
    assert_art_level()
    keep = {"WorldSettings", "Brush", "DefaultPhysicsVolume", "WorldDataLayers", "Landscape"}
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in list(eas.get_all_level_actors()):
        if actor.get_class().get_name() in keep:
            continue
        eas.destroy_actor(actor)
    assert_art_level()
    log("cleared L_Match_Art (not saved until the rebuild finishes)")


def place_level(meshes, materials):
    assert_art_level()
    spawn(unreal.StaticMeshActor, (0.0, 0.0, -32.0), label="Ground").static_mesh_component.set_static_mesh(meshes["ground"])
    pitch = spawn(unreal.StaticMeshActor, (0.0, 0.0, -PITCH_THICK * 0.5), label="Pitch")
    pitch.static_mesh_component.set_static_mesh(meshes["pitch"])

    goals = []
    for x, yaw, label in ((-GOAL_X, 0.0, "Goal_NegX"), (GOAL_X, 180.0, "Goal_PosX")):
        goal = spawn(unreal.StaticMeshActor, (x, 0.0, 0.0), (0.0, yaw, 0.0), label)
        goal.static_mesh_component.set_static_mesh(meshes["goal"])
        goals.append(goal)
        net = spawn(unreal.StaticMeshActor, (x, 0.0, 0.0), (0.0, yaw, 0.0), label.replace("Goal", "GoalNet"))
        net.static_mesh_component.set_static_mesh(meshes["net"])
        # A profile, not set_collision_enabled: the BlockAll profile re-applies on load (SEN-140 #5).
        net.static_mesh_component.set_collision_profile_name("NoCollision")

    place_stands(meshes["stand"])
    place_floods(meshes["flood"], meshes["lamp"])
    place_lighting(materials.get("clouds"))
    log("level actors placed")
    return goals


def place_stands(stand_mesh):
    actor = spawn(unreal.StaticMeshActor, (0.0, 0.0, 0.0), label="Stands")
    actor.static_mesh_component.set_visibility(False)
    actor.static_mesh_component.set_collision_profile_name("NoCollision")
    subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    gathered = subsystem.k2_gather_subobject_data_for_instance(actor)
    handles = gathered[0] if isinstance(gathered, tuple) else gathered
    log("stand subobjects: %s" % (handles,))
    if not handles:
        fail("Stands actor has no subobject handle (%s)" % (gathered,))
    params = unreal.AddNewSubobjectParams()
    setp(params, "parent_handle", handles[0])
    setp(params, "new_class", unreal.HierarchicalInstancedStaticMeshComponent.static_class())
    added = subsystem.add_new_subobject(params)
    log("added stand component: %s" % (added,))
    hism = actor.get_component_by_class(unreal.HierarchicalInstancedStaticMeshComponent)
    if not hism:
        fail("HierarchicalInstancedStaticMeshComponent was not added to Stands")
    hism.set_static_mesh(stand_mesh)
    hism.set_collision_profile_name("BlockAll")
    setp(hism, "mobility", unreal.ComponentMobility.STATIC)

    def add(location, yaw):
        hism.add_instance(xform(location, yaw), False)

    tiers = 8
    for tier in range(tiers):
        z = tier * 40.0
        y_north = PITCH_WID * 0.5 + 300.0 + tier * 80.0
        for i in range(34):
            x = -3300.0 + i * 200.0
            add((x, y_north, z), 0.0)
            add((x, -y_north, z), 180.0)
        x_east = GOAL_X + 500.0 + 40.0 + tier * 80.0
        for j in range(20):
            y = -1900.0 + j * 200.0
            add((x_east, y, z), -90.0)
            add((-x_east, y, z), 90.0)
    log("stand instances %s" % hism.get_instance_count())


def place_floods(pole_mesh, lamp_mesh):
    corners = ((4300.0, 3100.0), (4300.0, -3100.0), (-4300.0, 3100.0), (-4300.0, -3100.0))
    for index, (x, y) in enumerate(corners):
        yaw_look = unreal.MathLibrary.find_look_at_rotation(unreal.Vector(x, y, 0.0), unreal.Vector(0.0, 0.0, 0.0))
        pole = spawn(unreal.StaticMeshActor, (x, y, 0.0), (0.0, yaw_look.yaw, 0.0), "Floodlight_%d" % index)
        pole.static_mesh_component.set_static_mesh(pole_mesh)
        local_lamp = unreal.Vector(150.0, 0.0, 2220.0)
        try:
            quat = yaw_look.quaternion()
        except Exception:
            quat = unreal.MathLibrary.conv_rotator_to_quaternion(yaw_look)
        world_lamp = unreal.MathLibrary.quat_rotate_vector(quat, local_lamp)
        lamp_loc = (x + world_lamp.x, y + world_lamp.y, world_lamp.z)
        lamp = spawn(unreal.StaticMeshActor, lamp_loc, (0.0, yaw_look.yaw, 0.0), "FloodlightLamp_%d" % index)
        lamp.static_mesh_component.set_static_mesh(lamp_mesh)
        lamp.static_mesh_component.set_collision_profile_name("NoCollision")


def place_lighting(cloud_material):
    sun = spawn(unreal.DirectionalLight, (0.0, 0.0, 800.0), (-35.0, 40.0, 0.0), "Sun")
    light = sun.get_component_by_class(unreal.DirectionalLightComponent)
    setp(light, "intensity", SUN_LUX)
    setp(light, "mobility", unreal.ComponentMobility.MOVABLE)
    setp(light, "atmosphere_sun_light", True)
    setp(light, "use_temperature", True)
    setp(light, "temperature", 4800.0)
    setp(light, "cast_shadows", True)
    setp(light, "light_source_angle", 0.535)
    setp(light, "dynamic_shadow_distance_movable_light", 35000.0)

    spawn(unreal.SkyAtmosphere, (0.0, 0.0, 0.0), label="SkyAtmosphere")
    sky = spawn(unreal.SkyLight, (0.0, 0.0, 400.0), label="SkyLight")
    sky_light = sky.get_component_by_class(unreal.SkyLightComponent)
    setp(sky_light, "mobility", unreal.ComponentMobility.MOVABLE)
    setp(sky_light, "real_time_capture", False)  # captured once; real-time capture cost fps (SEN-140 #3)

    clouds = spawn(unreal.VolumetricCloud, (0.0, 0.0, 0.0), label="VolumetricClouds")
    cloud_comp = clouds.get_component_by_class(unreal.VolumetricCloudComponent)
    # Full-rate clouds cost ~20 ms in PIE; quarter sample counts measured 37 -> 20 ms (SEN-140 #3).
    for name in ("view_sample_count_scale", "shadow_view_sample_count_scale",
                 "reflection_view_sample_count_scale_value", "shadow_reflection_view_sample_count_scale_value"):
        setp(cloud_comp, name, 0.25)
    setp(cloud_comp, "tracing_max_distance", 20.0)  # km
    if cloud_material and cloud_comp:
        try:
            setp(cloud_comp, "material", cloud_material)
        except Exception as exc:
            log("cloud material assign: %s" % exc)
    try:
        setp(cloud_comp, "ground_albedo", unreal.Color(40, 90, 36, 255))
    except Exception as exc:
        log("cloud ground albedo: %s" % exc)

    fog = spawn(unreal.ExponentialHeightFog, (0.0, 0.0, 0.0), label="HeightFog")
    fog_comp = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    setp(fog_comp, "fog_density", 0.03)
    setp(fog_comp, "fog_inscattering_luminance", unreal.LinearColor(0.55, 0.62, 0.70, 1.0))  # horizon haze, not the default navy
    setp(fog_comp, "fog_height_falloff", 0.2)
    setp(fog_comp, "start_distance", 15000.0)  # keeps the pitch and stands clear, hazes the horizon

    volume = spawn(unreal.PostProcessVolume, (0.0, 0.0, 200.0), label="MatchPostProcess")
    setp(volume, "unbound", True)
    settings = volume.get_editor_property("settings")
    setp(settings, "override_bloom_intensity", True)
    setp(settings, "bloom_intensity", 0.3)
    setp(settings, "override_bloom_threshold", True)
    setp(settings, "bloom_threshold", 1.0)
    setp(settings, "override_auto_exposure_method", True)
    setp(settings, "auto_exposure_method", unreal.AutoExposureMethod.AEM_HISTOGRAM)
    setp(settings, "override_auto_exposure_min_brightness", True)
    setp(settings, "auto_exposure_min_brightness", EXPOSURE_EV100)
    setp(settings, "override_auto_exposure_max_brightness", True)
    setp(settings, "auto_exposure_max_brightness", EXPOSURE_EV100)
    setp(volume, "settings", settings)
    try:
        sky_light.recapture_sky()  # after clouds and fog exist, so the one capture includes them
    except Exception as exc:
        log("skylight recapture: %s" % exc)


def prepare_clouds():
    source = "/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst"
    dest = STADIUM_DIR + "/MI_AfternoonClouds"
    if not unreal.EditorAssetLibrary.does_asset_exist(source):
        log("engine cloud instance missing, using the volumetric cloud actor default")
        return None
    delete_if_present(dest)
    mi = unreal.EditorAssetLibrary.duplicate_asset(source, dest)
    if not mi:
        log("could not duplicate cloud material, using actor default")
        return None
    try:
        values = list(mi.get_editor_property("scalar_parameter_values"))
    except Exception as exc:
        log("cloud scalar params unreadable: %s" % exc)
        return mi
    changed = False
    for value in values:
        info = value.get_editor_property("parameter_info")
        name = str(info.get_editor_property("name"))
        if "cover" in name.lower():
            setp(value, "parameter_value", 0.45)
            changed = True
            log("cloud coverage parameter %s = 0.45" % name)
    if changed:
        setp(mi, "scalar_parameter_values", values)
    else:
        log("cloud scalar parameters: %s" % [str(v.get_editor_property("parameter_info").get_editor_property("name")) for v in values])
    return mi


def save_created(paths):
    assert_art_level()
    map_file = os.path.join(unreal.Paths.project_dir(), "Content", "Maps", "L_Match_Art.umap")
    if os.path.exists(map_file) and not os.access(map_file, os.W_OK):
        fail("L_Match_Art.umap is read-only: run git lfs lock Content/Maps/L_Match_Art.umap first")
    for path in paths:
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            if not unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False):
                log("WARNING asset save returned false for " + path)
    saved = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).save_current_level()
    log("save L_Match_Art returned %s" % saved)
    if saved is False:
        fail("L_Match_Art.umap was not saved")
    assert_art_level()


def bounds_text(actor):
    result = actor.get_actor_bounds(False)
    if isinstance(result, tuple) and len(result) >= 2:
        origin, extent = result[0], result[1]
    else:
        origin, extent = result.origin, result.box_extent
    return "origin=(%.1f, %.1f, %.1f) extent=(%.1f, %.1f, %.1f)" % (
        origin.x, origin.y, origin.z, extent.x, extent.y, extent.z
    )


def validate(goals):
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    labels = []
    triggers = []
    for actor in eas.get_all_level_actors():
        label = actor.get_actor_label()
        labels.append("%s [%s]" % (label, actor.get_class().get_name()))
        class_name = actor.get_class().get_name()
        if class_name not in ("WorldSettings", "Brush", "DefaultPhysicsVolume", "PostProcessVolume", "WorldDataLayers"):
            if "Trigger" in class_name or "SoccerGoal" in class_name or "SoccerBall" in class_name:
                triggers.append(class_name + " " + label)
    log("actors:\n  " + "\n  ".join(labels))
    if triggers:
        fail("unexpected gameplay actors: %s" % triggers)
    by_label = {actor.get_actor_label(): actor for actor in eas.get_all_level_actors()}
    for required in ("Pitch", "Goal_NegX", "Goal_PosX", "Stands", "Sun", "SkyAtmosphere", "SkyLight", "VolumetricClouds", "HeightFog", "MatchPostProcess"):
        if required not in by_label:
            fail("missing actor " + required)
    log("Pitch bounds " + bounds_text(by_label["Pitch"]))
    log("Goal_NegX bounds " + bounds_text(by_label["Goal_NegX"]))
    log("Goal_PosX bounds " + bounds_text(by_label["Goal_PosX"]))
    neg = by_label["Goal_NegX"].get_actor_location()
    pos = by_label["Goal_PosX"].get_actor_location()
    log("goal locations x=%.1f and x=%.1f" % (neg.x, pos.x))
    if abs(neg.x + GOAL_X) > 1.0 or abs(pos.x - GOAL_X) > 1.0:
        fail("goal X positions are not ±%.0f" % GOAL_X)
    for label in ("GoalNet_NegX", "GoalNet_PosX"):
        comp = by_label[label].static_mesh_component
        enabled = comp.get_collision_enabled()
        profile = str(comp.get_collision_profile_name())
        log("%s collision %s profile %s" % (label, enabled, profile))
        if enabled != unreal.CollisionEnabled.NO_COLLISION or profile != "NoCollision":
            fail(label + " must not collide")
    spots = [a.get_actor_label() for a in eas.get_all_level_actors() if isinstance(a, unreal.SpotLight)]
    if spots:
        fail("floodlights must be meshes only, found spotlights %s" % spots)
    pitch_tex = unreal.EditorAssetLibrary.load_asset(PITCH_DIR + "/T_Pitch_Albedo")
    size = (pitch_tex.blueprint_get_size_x(), pitch_tex.blueprint_get_size_y())
    mips = str(pitch_tex.get_editor_property("mip_gen_settings"))
    log("T_Pitch_Albedo %dx%d mips %s" % (size[0], size[1], mips))
    if size != (PITCH_TEX_W, PITCH_TEX_H) or "NO_MIPMAPS" in mips.upper():
        fail("T_Pitch_Albedo must be %dx%d with mips" % (PITCH_TEX_W, PITCH_TEX_H))
    ball = unreal.EditorAssetLibrary.load_asset(BALL_DIR + "/SM_Ball")
    ball_bounds = ball.get_bounds()
    log("SM_Ball bounds origin=%s extent=%s" % (ball_bounds.origin, ball_bounds.box_extent))
    extent = ball_bounds.box_extent
    diameter = max(extent.x, extent.y, extent.z) * 2.0
    if abs(diameter - 2.0 * BALL_RADIUS) > 1.0:
        fail("SM_Ball diameter %.2f is not about 22 cm" % diameter)
    pp = by_label["MatchPostProcess"]
    settings = pp.get_editor_property("settings")
    log(
        "post process unbound=%s bloom=%s min=%s max=%s"
        % (
            pp.get_editor_property("unbound"),
            settings.get_editor_property("bloom_intensity"),
            settings.get_editor_property("auto_exposure_min_brightness"),
            settings.get_editor_property("auto_exposure_max_brightness"),
        )
    )
    log("VALIDATION_OK")


def main():
    os.makedirs(SRC_DIR, exist_ok=True)
    log("build start")
    for folder in (PITCH_DIR, STADIUM_DIR, BALL_DIR):
        unreal.EditorAssetLibrary.make_directory(folder)
    clear_art_level()

    owned = [
        PITCH_DIR + "/SM_Pitch",
        PITCH_DIR + "/M_Pitch",
        PITCH_DIR + "/MI_Pitch",
        PITCH_DIR + "/T_Pitch_Albedo",
        STADIUM_DIR + "/SM_Ground",
        STADIUM_DIR + "/M_Ground",
        STADIUM_DIR + "/SM_Goal",
        STADIUM_DIR + "/M_Goal",
        STADIUM_DIR + "/MI_Goal",
        STADIUM_DIR + "/SM_GoalNet",
        STADIUM_DIR + "/M_Net",
        STADIUM_DIR + "/SM_StandBlock",
        STADIUM_DIR + "/M_Concrete",
        STADIUM_DIR + "/SM_Floodlight",
        STADIUM_DIR + "/M_Floodlight",
        STADIUM_DIR + "/SM_FloodlightLamp",
        STADIUM_DIR + "/M_FloodlightLamp",
        STADIUM_DIR + "/MI_AfternoonClouds",
        BALL_DIR + "/SM_Ball",
        BALL_DIR + "/M_Ball",
        BALL_DIR + "/MI_Ball",
        BALL_DIR + "/T_Ball_Panels",
    ]
    if KEEP_BALL:
        owned = [p for p in owned if not p.startswith(BALL_DIR)]
    for path in owned:
        delete_if_present(path)

    pitch_png = os.path.join(SRC_DIR, "T_Pitch_Albedo.png")
    ball_png = os.path.join(SRC_DIR, "T_Ball_Panels.png")
    build_pitch_texture(pitch_png)
    if not KEEP_BALL:
        build_ball_texture(ball_png)
    pitch_tex = import_texture(pitch_png, PITCH_DIR, "T_Pitch_Albedo")
    ball_tex = None if KEEP_BALL else import_texture(ball_png, BALL_DIR, "T_Ball_Panels")

    m_pitch = make_pitch_material(pitch_tex)
    mi_pitch = make_instance("MI_Pitch", PITCH_DIR, m_pitch)
    m_ground = make_constant_material("M_Ground", STADIUM_DIR, (0.06, 0.09, 0.04), 0.95)
    m_goal = make_constant_material("M_Goal", STADIUM_DIR, (0.92, 0.92, 0.90), 0.38)
    mi_goal = make_instance("MI_Goal", STADIUM_DIR, m_goal)
    m_net = make_constant_material("M_Net", STADIUM_DIR, (0.85, 0.85, 0.82), 0.6, two_sided=True)
    m_concrete = make_constant_material("M_Concrete", STADIUM_DIR, (0.42, 0.42, 0.40), 0.88)
    m_flood = make_constant_material("M_Floodlight", STADIUM_DIR, (0.03, 0.03, 0.035), 0.45)
    m_lamp = make_constant_material("M_FloodlightLamp", STADIUM_DIR, (0.05, 0.05, 0.05), 0.3, emissive=(1.0, 0.94, 0.78), emissive_scale=LAMP_EMISSIVE)
    m_ball = None if KEEP_BALL else make_ball_material(ball_tex)
    mi_ball = None if KEEP_BALL else make_instance("MI_Ball", BALL_DIR, m_ball)

    meshes = {
        "pitch": build_primitive_mesh(PITCH_DIR + "/SM_Pitch", "pitch"),
        "ground": build_primitive_mesh(STADIUM_DIR + "/SM_Ground", "ground"),
        "goal": build_goal_mesh(),
        "net": build_primitive_mesh(STADIUM_DIR + "/SM_GoalNet", "net"),
        "stand": build_primitive_mesh(STADIUM_DIR + "/SM_StandBlock", "stand"),
        "flood": build_primitive_mesh(STADIUM_DIR + "/SM_Floodlight", "floodlight"),
        "lamp": build_primitive_mesh(STADIUM_DIR + "/SM_FloodlightLamp", "lamp"),
        "ball": None if KEEP_BALL else build_primitive_mesh(BALL_DIR + "/SM_Ball", "ball"),
    }
    assign_material(meshes["pitch"], mi_pitch)
    assign_material(meshes["ground"], m_ground)
    assign_material(meshes["goal"], mi_goal)
    assign_material(meshes["net"], m_net)
    assign_material(meshes["stand"], m_concrete)
    assign_material(meshes["flood"], m_flood)
    assign_material(meshes["lamp"], m_lamp)
    if not KEEP_BALL:
        assign_material(meshes["ball"], mi_ball)

    net_body = meshes["net"].get_editor_property("body_setup")
    try:
        instance = net_body.get_editor_property("default_instance")
        setp(instance, "collision_enabled", unreal.CollisionEnabled.NO_COLLISION)
        setp(net_body, "default_instance", instance)
    except Exception as exc:
        log("net default collision: %s" % exc)

    clouds = prepare_clouds()
    place_level(meshes, {"clouds": clouds})
    try:
        unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).set_level_viewport_camera_info(
            unreal.Vector(-7800.0, -6200.0, 2800.0),
            unreal.Rotator(pitch=-22.0, yaw=38.0, roll=0.0),
        )
    except Exception as exc:
        log("camera: %s" % exc)
    save_created(owned)
    validate([])
    log("BUILD_OK")


if __name__ == "__main__":
    try:
        main()
    except Exception:
        log(traceback.format_exc())
    if os.environ.get("P1_QUIT") == "1":
        log("requesting editor quit")
        try:
            unreal.SystemLibrary.execute_console_command(editor_world(), "QUIT_EDITOR")
        except Exception as exc:
            log("quit failed: %s" % exc)
