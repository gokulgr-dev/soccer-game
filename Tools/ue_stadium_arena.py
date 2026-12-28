"""SEN-200: close the match stadium into a packed bowl.

Keeps the pitch, goals, nets, P3 materials and existing match lighting.
Does not clear L_Match_Art and does not run ue_build_match_art.py.

  UnrealEditor.exe SoccerGame.uproject -ExecCmds="py C:/Users/Asmita/Desktop/SoccerGamev1/soccer-game/Tools/ue_stadium_arena.py" -unattended -windowed
Wait for Saved/StadiumArenaReport.txt to say BUILD_OK. STADIUM_QUIT=1 quits when done.
"""
import math
import os
import struct
import traceback
import zlib

import unreal

ART_LEVEL = "/Game/Maps/L_Match_Art"
STADIUM_DIR = "/Game/Environments/Stadium"
CROWD_MESH = "/Game/Crowd/Dude/SM_DudeFan"
CROWD_MAT = "/Game/Crowd/Dude/M_CrowdFan_VAT"
FAN_MAT_FALLBACK = "/Game/Crowd/Dude/M_CrowdFan_VAT"

PITCH_HALF_L = 3100.0
PITCH_HALF_W = 1950.0
STAND_TIERS = 8
STAND_RISE = 40.0
STAND_DEPTH = 80.0
STAND_WIDTH = 200.0
FIRST_NORTH_Y = PITCH_HALF_W + 300.0
FIRST_EAST_X = PITCH_HALF_L + 540.0
WALL_X = 5400.0
WALL_Y = 4200.0
WALL_H = 2600.0
ROOF_Z = 2100.0
ROOF_INNER_X = 3400.0
ROOF_INNER_Y = 2300.0
LED_H = 90.0
LED_D = 18.0

REPORT_PATH = os.path.join(unreal.Paths.project_saved_dir(), "StadiumArenaReport.txt")
SRC_DIR = os.path.join(unreal.Paths.project_saved_dir(), "StadiumSource")
LINES = []
OWNED_PREFIXES = ("Stadium_", "Night_", "LED_", "CrowdFill_")


def log(msg):
    text = "STADIUM " + str(msg)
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


def fill(rgb, width, height, color):
    rgb[:] = color * (width * height)


def rect(rgb, width, height, x0, y0, x1, y1, color):
    xa, xb = max(0, min(x0, x1)), min(width, max(x0, x1))
    ya, yb = max(0, min(y0, y1)), min(height, max(y0, y1))
    stamp = color * (xb - xa)
    for y in range(ya, yb):
        start = (y * width + xa) * 3
        rgb[start:start + (xb - xa) * 3] = stamp


def glyph_bar(rgb, width, height, x, y, w, h, color):
    rect(rgb, width, height, x, y, x + w, y + h, color)


def paint_block_text(rgb, width, height, text, x, y, scale, color):
    """Tiny 3x5 caps so LED boards and the scoreboard read at broadcast distance."""
    glyphs = {
        "A": ("010", "101", "111", "101", "101"),
        "B": ("110", "101", "110", "101", "110"),
        "C": ("011", "100", "100", "100", "011"),
        "D": ("110", "101", "101", "101", "110"),
        "E": ("111", "100", "110", "100", "111"),
        "G": ("011", "100", "101", "101", "011"),
        "I": ("111", "010", "010", "010", "111"),
        "K": ("101", "101", "110", "101", "101"),
        "L": ("100", "100", "100", "100", "111"),
        "N": ("101", "111", "111", "101", "101"),
        "O": ("010", "101", "101", "101", "010"),
        "R": ("110", "101", "110", "101", "101"),
        "S": ("011", "100", "010", "001", "110"),
        "T": ("111", "010", "010", "010", "010"),
        "U": ("101", "101", "101", "101", "111"),
        "V": ("101", "101", "101", "101", "010"),
        "Y": ("101", "101", "010", "010", "010"),
        "0": ("111", "101", "101", "101", "111"),
        " ": ("000", "000", "000", "000", "000"),
        "-": ("000", "000", "111", "000", "000"),
        ":": ("000", "010", "000", "010", "000"),
    }
    cursor = x
    for ch in text:
        rows = glyphs.get(ch, glyphs[" "])
        for gy, row in enumerate(rows):
            for gx, bit in enumerate(row):
                if bit == "1":
                    glyph_bar(rgb, width, height, cursor + gx * scale, y + gy * scale, scale, scale, color)
        cursor += 4 * scale


def build_led_texture(path):
    width, height = 1024, 128
    rgb = bytearray(width * height * 3)
    fill(rgb, width, height, bytes((8, 10, 18)))
    panels = (
        (0, bytes((180, 16, 24)), bytes((250, 250, 246)), "CATSTANBUL"),
        (256, bytes((12, 90, 28)), bytes((250, 250, 246)), "DUBLIN DUCKS"),
        (512, bytes((18, 18, 22)), bytes((255, 210, 40)), "MATCHDAY"),
        (768, bytes((20, 40, 120)), bytes((250, 250, 246)), "SOCCER GAME"),
    )
    for x0, bg, fg, label in panels:
        rect(rgb, width, height, x0 + 4, 8, x0 + 252, 120, bg)
        paint_block_text(rgb, width, height, label, x0 + 18, 44, 4, fg)
    write_png(path, width, height, rgb)
    log("LED texture -> %s" % path)


def build_scoreboard_texture(path):
    width, height = 1024, 512
    rgb = bytearray(width * height * 3)
    fill(rgb, width, height, bytes((6, 8, 14)))
    rect(rgb, width, height, 24, 24, 1000, 488, bytes((12, 16, 28)))
    rect(rgb, width, height, 40, 40, 500, 200, bytes((170, 18, 28)))
    rect(rgb, width, height, 524, 40, 984, 200, bytes((16, 92, 32)))
    paint_block_text(rgb, width, height, "CATSTANBUL", 70, 90, 8, bytes((250, 250, 246)))
    paint_block_text(rgb, width, height, "DUBLIN DUCKS", 548, 90, 7, bytes((250, 250, 246)))
    paint_block_text(rgb, width, height, "0  -  0", 360, 280, 14, bytes((255, 220, 60)))
    paint_block_text(rgb, width, height, "1ST HALF", 390, 420, 6, bytes((200, 210, 220)))
    write_png(path, width, height, rgb)
    log("scoreboard texture -> %s" % path)


def import_texture(png_path, dest_dir, asset_name, wrap=True):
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
        fail("texture import failed for %s" % asset_path)
    setp(tex, "srgb", True)
    addr = unreal.TextureAddress.TA_WRAP if wrap else unreal.TextureAddress.TA_CLAMP
    setp(tex, "address_x", addr)
    setp(tex, "address_y", unreal.TextureAddress.TA_CLAMP)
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
    ordered = []
    for pin in list(pins) + discovered:
        if pin not in ordered:
            ordered.append(pin)
    for out_pin in outputs:
        for pin in ordered:
            try:
                if unreal.MaterialEditingLibrary.connect_material_expressions(src, out_pin, dst, pin):
                    return pin
            except Exception:
                pass
    fail("could not connect %s -> %s" % (src.get_name(), dst.get_name()))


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


def make_constant_material(name, folder, color, roughness, *, emissive=None, emissive_scale=8.0, two_sided=False, metallic=0.0):
    mat = make_material(name, folder)
    if two_sided:
        setp(mat, "two_sided", True)
    base = color_expr(mat, color, -300, 0)
    connect_property(base, unreal.MaterialProperty.MP_BASE_COLOR)
    rough = const_expr(mat, roughness, -300, 180)
    connect_property(rough, unreal.MaterialProperty.MP_ROUGHNESS)
    if metallic:
        metal = const_expr(mat, metallic, -300, 260)
        connect_property(metal, unreal.MaterialProperty.MP_METALLIC)
    if emissive is not None:
        emit_color = color_expr(mat, emissive, -500, 360)
        scale = const_expr(mat, emissive_scale, -500, 520)
        mul = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, 420)
        connect(emit_color, "", mul, ["A"])
        connect(scale, "", mul, ["B"])
        connect_property(mul, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish_material(mat)
    return mat


def make_textured_material(name, folder, texture, *, roughness=0.55, emissive=False, emissive_scale=6.0, panner=False):
    mat = make_material(name, folder)
    sample = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -250, 0)
    setp(sample, "texture", texture)
    if panner:
        uv = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -900, 0)
        panner_node = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionPanner, -600, 0)
        setp(panner_node, "speed_x", 0.04)
        setp(panner_node, "speed_y", 0.0)
        connect(uv, "", panner_node, ["Coordinate"])
        connect(panner_node, "", sample, ["Coordinates", "UVs"])
    connect_property(sample, unreal.MaterialProperty.MP_BASE_COLOR)
    rough = const_expr(mat, roughness, -250, 220)
    connect_property(rough, unreal.MaterialProperty.MP_ROUGHNESS)
    if emissive:
        scale = const_expr(mat, emissive_scale, -250, 360)
        mul = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionMultiply, -40, 300)
        connect(sample, "RGB", mul, ["A"])
        connect(scale, "", mul, ["B"])
        connect_property(mul, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish_material(mat)
    return mat


def xform(location, yaw=0.0, scale=(1.0, 1.0, 1.0)):
    transform = unreal.Transform()
    transform.translation = unreal.Vector(location[0], location[1], location[2])
    rotator = unreal.Rotator(pitch=0.0, yaw=yaw, roll=0.0)
    try:
        quat = rotator.quaternion()
    except Exception:
        quat = unreal.MathLibrary.conv_rotator_to_quaternion(rotator)
    transform.rotation = quat
    transform.scale3d = unreal.Vector(scale[0], scale[1], scale[2])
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
    fail("origin mode %s missing" % name)


def append_box(mesh, location, size, yaw=0.0, origin="Center"):
    unreal.GeometryScript_Primitives.append_box(
        mesh,
        primitive_options(),
        xform(location, yaw),
        float(size[0]),
        float(size[1]),
        float(size[2]),
        0, 0, 0,
        origin_mode(origin),
    )
    return mesh


def append_cylinder(mesh, location, radius, height, yaw=0.0):
    unreal.GeometryScript_Primitives.append_cylinder(
        mesh,
        primitive_options(),
        xform(location, yaw),
        float(radius),
        float(height),
        10,
        1,
        True,
        origin_mode("Base"),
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
    if enable_collision:
        body = static_mesh.get_editor_property("body_setup")
        flag = unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE
        setp(body, "collision_trace_flag", flag)
    log("mesh %s" % asset_path)
    return static_mesh


def assign_material(static_mesh, material):
    static_mesh.set_material(0, material)


def spawn(cls, location, rotation=(0.0, 0.0, 0.0), label=""):
    loc = unreal.Vector(float(location[0]), float(location[1]), float(location[2]))
    rot = unreal.Rotator(pitch=float(rotation[0]), yaw=float(rotation[1]), roll=float(rotation[2]))
    actor = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_class(
        actor_class=cls, location=loc, rotation=rot,
    )
    if not actor:
        fail("failed to spawn %s" % cls)
    actor.set_actor_location(loc, False, True)
    actor.set_actor_rotation(rot, True)
    if label:
        actor.set_actor_label(label)
    return actor


def spawn_mesh(mesh, material, location, rotation, label, collision="NoCollision"):
    actor = spawn(unreal.StaticMeshActor, location, rotation, label)
    comp = actor.static_mesh_component
    comp.set_static_mesh(mesh)
    if material:
        comp.set_material(0, material)
    comp.set_collision_profile_name(collision)
    return actor


def add_hism(actor, mesh, material, collision="NoCollision"):
    actor.static_mesh_component.set_visibility(False)
    actor.static_mesh_component.set_collision_profile_name("NoCollision")
    subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    gathered = subsystem.k2_gather_subobject_data_for_instance(actor)
    handles = gathered[0] if isinstance(gathered, tuple) else gathered
    if not handles:
        fail("no subobject handle on %s" % actor.get_actor_label())
    params = unreal.AddNewSubobjectParams()
    setp(params, "parent_handle", handles[0])
    setp(params, "new_class", unreal.HierarchicalInstancedStaticMeshComponent.static_class())
    subsystem.add_new_subobject(params)
    hism = actor.get_component_by_class(unreal.HierarchicalInstancedStaticMeshComponent)
    if not hism:
        fail("HISM missing on %s" % actor.get_actor_label())
    hism.set_static_mesh(mesh)
    if material:
        hism.set_material(0, material)
    hism.set_collision_profile_name(collision)
    setp(hism, "mobility", unreal.ComponentMobility.STATIC)
    return hism


def load_level():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if les.is_in_play_in_editor():
        les.editor_request_end_play()
    world = editor_world()
    if not (world and world.get_path_name().startswith(ART_LEVEL + ".")):
        if not les.load_level(ART_LEVEL):
            fail("load_level failed for " + ART_LEVEL)
    assert_art_level()
    map_file = os.path.join(unreal.Paths.project_dir(), "Content", "Maps", "L_Match_Art.umap")
    if os.path.exists(map_file) and not os.access(map_file, os.W_OK):
        fail("L_Match_Art.umap is read-only: run git lfs lock Content/Maps/L_Match_Art.umap first")


def clear_previous():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    removed = 0
    for actor in list(eas.get_all_level_actors()):
        label = str(actor.get_actor_label())
        if label.startswith(OWNED_PREFIXES) or label.startswith("Crowd_"):
            eas.destroy_actor(actor)
            removed += 1
    log("removed previous stadium/crowd actors: %d" % removed)


def hide_blockout_stands():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        if actor.get_actor_label() != "Stands":
            continue
        for comp in actor.get_components_by_class(unreal.PrimitiveComponent):
            try:
                comp.set_visibility(False, True)
            except Exception:
                pass
        log("hid P1 Stands rendering, kept collision")
        return
    log("WARNING no Stands actor to hide")


def stand_seats():
    seats = []
    for tier in range(STAND_TIERS):
        z = 50.0 + tier * STAND_RISE
        y_north = FIRST_NORTH_Y + tier * STAND_DEPTH - 15.0
        for i in range(34):
            x = -3300.0 + i * STAND_WIDTH
            seats.append(((x, y_north, z), 180.0, (i + tier) % 4, i + tier * 101))
            seats.append(((x, -y_north, z), 0.0, (i + tier + 1) % 4, i + tier * 101 + 17))
        x_east = FIRST_EAST_X + tier * STAND_DEPTH - 15.0
        for j in range(20):
            y = -1900.0 + j * STAND_WIDTH
            seats.append(((x_east, y, z), 180.0, (j + tier) % 2, j + tier * 101 + 200))  # yaw overwritten below
            seats.append(((-x_east, y, z), 0.0, 2 + ((j + tier) % 2), j + tier * 101 + 400))
    # Fix east/west facing: east fans look toward -X (yaw 180), west toward +X (yaw 0).
    fixed = []
    for loc, yaw, team, salt in seats:
        if loc[0] > 3000.0:
            yaw = 180.0
            team = (salt % 2)
        elif loc[0] < -3000.0:
            yaw = 0.0
            team = 2 + (salt % 2)
        elif loc[1] > 0.0:
            yaw = -90.0
        else:
            yaw = 90.0
        # denser bowl: a second fan on the same step, offset along the row
        fixed.append((loc, yaw, team, salt))
        along = (18.0, 0.0, 0.0) if abs(loc[1]) > abs(loc[0]) * 0.4 else (0.0, 18.0, 0.0)
        loc2 = (loc[0] + along[0], loc[1] + along[1], loc[2])
        fixed.append((loc2, yaw, (team + 1) % 4, salt + 9000))
    # corners
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            for tier in range(STAND_TIERS):
                z = 50.0 + tier * STAND_RISE
                for k in range(8):
                    x = sx * (FIRST_EAST_X + tier * STAND_DEPTH - 15.0 + k * 18.0)
                    y = sy * (FIRST_NORTH_Y + tier * STAND_DEPTH - 15.0 + (7 - k) * 18.0)
                    yaw = math.degrees(math.atan2(-y, -x))
                    team = 0 if sx > 0 else 2
                    fixed.append(((x, y, z), yaw, team + (k % 2), 20000 + int(sx + 2) * 1000 + int(sy + 2) * 100 + tier * 10 + k))
    return fixed


def build_bowl_mesh():
    mesh = new_mesh()
    for tier in range(STAND_TIERS):
        z = tier * STAND_RISE
        y_north = FIRST_NORTH_Y + tier * STAND_DEPTH
        for i in range(34):
            x = -3300.0 + i * STAND_WIDTH
            append_box(mesh, (x, y_north, z), (STAND_WIDTH, STAND_DEPTH, 50.0), 0.0, "Base")
            append_box(mesh, (x, -y_north, z), (STAND_WIDTH, STAND_DEPTH, 50.0), 0.0, "Base")
        x_east = FIRST_EAST_X + tier * STAND_DEPTH
        for j in range(20):
            y = -1900.0 + j * STAND_WIDTH
            append_box(mesh, (x_east, y, z), (STAND_DEPTH, STAND_WIDTH, 50.0), 0.0, "Base")
            append_box(mesh, (-x_east, y, z), (STAND_DEPTH, STAND_WIDTH, 50.0), 0.0, "Base")
        # corner terraces so the bowl is closed
        for sx in (-1.0, 1.0):
            for sy in (-1.0, 1.0):
                cx = sx * (FIRST_EAST_X + 80.0 + tier * STAND_DEPTH)
                cy = sy * (FIRST_NORTH_Y + 80.0 + tier * STAND_DEPTH)
                append_box(mesh, (cx, cy, z), (420.0, 420.0, 50.0), 0.0, "Base")
    # outer walls
    append_box(mesh, (0.0, WALL_Y, 0.0), (WALL_X * 2.0 + 80.0, 80.0, WALL_H), 0.0, "Base")
    append_box(mesh, (0.0, -WALL_Y, 0.0), (WALL_X * 2.0 + 80.0, 80.0, WALL_H), 0.0, "Base")
    append_box(mesh, (WALL_X, 0.0, 0.0), (80.0, WALL_Y * 2.0, WALL_H), 0.0, "Base")
    append_box(mesh, (-WALL_X, 0.0, 0.0), (80.0, WALL_Y * 2.0, WALL_H), 0.0, "Base")
    # apron strips around the pitch only: a full slab would cover the grass and steal collision
    apron_z = -8.0
    apron_h = 8.0
    run_off = 80.0
    append_box(mesh, (0.0, PITCH_HALF_W + (WALL_Y - PITCH_HALF_W) * 0.5, apron_z),
               (WALL_X * 2.0 - 40.0, WALL_Y - PITCH_HALF_W - run_off, apron_h), 0.0, "Base")
    append_box(mesh, (0.0, -(PITCH_HALF_W + (WALL_Y - PITCH_HALF_W) * 0.5), apron_z),
               (WALL_X * 2.0 - 40.0, WALL_Y - PITCH_HALF_W - run_off, apron_h), 0.0, "Base")
    append_box(mesh, (PITCH_HALF_L + (WALL_X - PITCH_HALF_L) * 0.5, 0.0, apron_z),
               (WALL_X - PITCH_HALF_L - run_off, PITCH_HALF_W * 2.0, apron_h), 0.0, "Base")
    append_box(mesh, (-(PITCH_HALF_L + (WALL_X - PITCH_HALF_L) * 0.5), 0.0, apron_z),
               (WALL_X - PITCH_HALF_L - run_off, PITCH_HALF_W * 2.0, apron_h), 0.0, "Base")
    return create_static_mesh(mesh, STADIUM_DIR + "/SM_StadiumBowl", True)


def build_roof_mesh():
    mesh = new_mesh()
    thickness = 36.0
    # four canopy slabs, open over the pitch
    append_box(mesh, (0.0, (ROOF_INNER_Y + WALL_Y) * 0.5, ROOF_Z), (WALL_X * 2.0, WALL_Y - ROOF_INNER_Y, thickness))
    append_box(mesh, (0.0, -(ROOF_INNER_Y + WALL_Y) * 0.5, ROOF_Z), (WALL_X * 2.0, WALL_Y - ROOF_INNER_Y, thickness))
    append_box(mesh, ((ROOF_INNER_X + WALL_X) * 0.5, 0.0, ROOF_Z), (WALL_X - ROOF_INNER_X, ROOF_INNER_Y * 2.0, thickness))
    append_box(mesh, (-(ROOF_INNER_X + WALL_X) * 0.5, 0.0, ROOF_Z), (WALL_X - ROOF_INNER_X, ROOF_INNER_Y * 2.0, thickness))
    # fascia
    append_box(mesh, (0.0, ROOF_INNER_Y, ROOF_Z - 40.0), (ROOF_INNER_X * 2.0, 24.0, 80.0))
    append_box(mesh, (0.0, -ROOF_INNER_Y, ROOF_Z - 40.0), (ROOF_INNER_X * 2.0, 24.0, 80.0))
    append_box(mesh, (ROOF_INNER_X, 0.0, ROOF_Z - 40.0), (24.0, ROOF_INNER_Y * 2.0, 80.0))
    append_box(mesh, (-ROOF_INNER_X, 0.0, ROOF_Z - 40.0), (24.0, ROOF_INNER_Y * 2.0, 80.0))
    # truss posts
    for x, y in ((WALL_X - 80.0, WALL_Y - 80.0), (WALL_X - 80.0, -WALL_Y + 80.0),
                 (-WALL_X + 80.0, WALL_Y - 80.0), (-WALL_X + 80.0, -WALL_Y + 80.0),
                 (0.0, WALL_Y - 80.0), (0.0, -WALL_Y + 80.0),
                 (WALL_X - 80.0, 0.0), (-WALL_X + 80.0, 0.0)):
        append_cylinder(mesh, (x, y, 0.0), 28.0, ROOF_Z)
    return create_static_mesh(mesh, STADIUM_DIR + "/SM_StadiumRoof", False)


def build_seat_mesh():
    mesh = new_mesh()
    append_box(mesh, (0.0, 0.0, 0.0), (46.0, 38.0, 8.0), 0.0, "Base")
    append_box(mesh, (0.0, -16.0, 8.0), (46.0, 8.0, 42.0), 0.0, "Base")
    return create_static_mesh(mesh, STADIUM_DIR + "/SM_StadiumSeat", False)


def build_led_mesh():
    mesh = new_mesh()
    append_box(mesh, (0.0, 0.0, LED_H * 0.5), (400.0, LED_D, LED_H), 0.0, "Base")
    return create_static_mesh(mesh, STADIUM_DIR + "/SM_LedBoard", False)


def build_dugout_mesh():
    mesh = new_mesh()
    append_box(mesh, (0.0, 0.0, 0.0), (520.0, 180.0, 12.0), 0.0, "Base")
    append_box(mesh, (0.0, -80.0, 12.0), (520.0, 16.0, 140.0), 0.0, "Base")
    append_box(mesh, (0.0, 0.0, 150.0), (540.0, 200.0, 12.0), 0.0, "Base")
    append_box(mesh, (-250.0, 0.0, 12.0), (16.0, 180.0, 140.0), 0.0, "Base")
    append_box(mesh, (250.0, 0.0, 12.0), (16.0, 180.0, 140.0), 0.0, "Base")
    append_box(mesh, (0.0, 20.0, 20.0), (480.0, 40.0, 36.0), 0.0, "Base")
    return create_static_mesh(mesh, STADIUM_DIR + "/SM_Dugout", True)


def build_tunnel_mesh():
    mesh = new_mesh()
    append_box(mesh, (0.0, 0.0, 0.0), (280.0, 220.0, 20.0), 0.0, "Base")
    append_box(mesh, (-130.0, 0.0, 20.0), (20.0, 220.0, 260.0), 0.0, "Base")
    append_box(mesh, (130.0, 0.0, 20.0), (20.0, 220.0, 260.0), 0.0, "Base")
    append_box(mesh, (0.0, 0.0, 280.0), (280.0, 220.0, 20.0), 0.0, "Base")
    append_box(mesh, (0.0, 100.0, 20.0), (240.0, 16.0, 260.0), 0.0, "Base")
    return create_static_mesh(mesh, STADIUM_DIR + "/SM_Tunnel", True)


def build_flag_mesh():
    mesh = new_mesh()
    append_cylinder(mesh, (0.0, 0.0, 0.0), 3.0, 150.0)
    append_box(mesh, (28.0, 0.0, 128.0), (52.0, 2.0, 32.0))
    return create_static_mesh(mesh, STADIUM_DIR + "/SM_CornerFlag", False)


def build_banner_mesh():
    mesh = new_mesh()
    append_box(mesh, (0.0, 0.0, 0.0), (180.0, 6.0, 90.0))
    return create_static_mesh(mesh, STADIUM_DIR + "/SM_Banner", False)


def build_photographer_mesh():
    mesh = new_mesh()
    append_cylinder(mesh, (0.0, 0.0, 0.0), 8.0, 70.0)
    append_box(mesh, (0.0, 0.0, 78.0), (28.0, 18.0, 36.0))
    append_box(mesh, (18.0, 0.0, 92.0), (22.0, 10.0, 10.0))
    append_cylinder(mesh, (-16.0, 10.0, 0.0), 2.0, 90.0)
    append_cylinder(mesh, (-16.0, -10.0, 0.0), 2.0, 90.0)
    return create_static_mesh(mesh, STADIUM_DIR + "/SM_Photographer", False)


def build_scoreboard_mesh():
    mesh = new_mesh()
    append_box(mesh, (0.0, 0.0, 0.0), (40.0, 720.0, 400.0))
    append_box(mesh, (0.0, 0.0, -230.0), (24.0, 40.0, 80.0))
    return create_static_mesh(mesh, STADIUM_DIR + "/SM_Scoreboard", False)


def build_flood_rig_mesh():
    mesh = new_mesh()
    append_box(mesh, (0.0, 0.0, 0.0), (220.0, 40.0, 18.0))
    for i in range(6):
        append_box(mesh, (-90.0 + i * 36.0, 18.0, -8.0), (28.0, 22.0, 16.0))
    return create_static_mesh(mesh, STADIUM_DIR + "/SM_FloodRig", False)


def place_hism_group(label, mesh, material, transforms, collision="NoCollision"):
    actor = spawn(unreal.StaticMeshActor, (0.0, 0.0, 0.0), label=label)
    hism = add_hism(actor, mesh, material, collision)
    for transform in transforms:
        hism.add_instance(transform, False)
    log("%s instances %s" % (label, hism.get_instance_count()))
    return actor, hism


def place_crowd(fan_mesh, fan_mat):
    actor = spawn(unreal.StaticMeshActor, (0.0, 0.0, 0.0), label="CrowdFill_Bowl")
    hism = add_hism(actor, fan_mesh, fan_mat, "NoCollision")
    try:
        setp(hism, "num_custom_data_floats", 6)
    except Exception as exc:
        log("custom data floats: %s" % exc)
    hism.set_cast_shadow(False)
    try:
        hism.set_cull_distances(0, 14000)
    except Exception:
        pass
    seats = stand_seats()
    transforms = []
    for loc, yaw, team, salt in seats:
        jitter = ((salt * 17) % 100) / 100.0
        scale = 0.94 + jitter * 0.12
        transforms.append(xform(loc, yaw - 90.0, (scale, scale, scale)))
    hism.add_instances(transforms, False, True)
    for index, (loc, yaw, team, salt) in enumerate(seats):
        clip = 0.0 if (salt % 2 == 0) else 1.0
        look = float(salt % 16)
        data = (float(salt % 30) * 0.1, -100.0, clip, clip, float(team), look)
        for channel, value in enumerate(data):
            try:
                hism.set_custom_data_value(index, channel, value, False)
            except Exception:
                try:
                    hism.set_custom_data(index, list(data), False)
                    break
                except Exception as exc:
                    if index == 0:
                        log("custom data write failed: %s" % exc)
                    break
    try:
        hism.mark_render_state_dirty()
    except Exception:
        pass
    log("crowd fill instances %s" % hism.get_instance_count())
    return actor


def place_seats(seat_mesh, materials):
    groups = {0: [], 1: [], 2: [], 3: []}
    for loc, yaw, team, salt in stand_seats():
        groups[team % 4].append(xform((loc[0], loc[1], loc[2] - 8.0), yaw))
    labels = ("Stadium_Seats_CatRed", "Stadium_Seats_CatWhite", "Stadium_Seats_DuckGreen", "Stadium_Seats_DuckBrown")
    for team, label in enumerate(labels):
        place_hism_group(label, seat_mesh, materials[team], groups[team])


def place_leds(led_mesh, led_mat):
    boards = []
    y = PITCH_HALF_W + 70.0
    for i in range(16):
        x = -3000.0 + i * 400.0
        boards.append((x, y, 0.0, 0.0))
        boards.append((x, -y, 0.0, 180.0))
    x = PITCH_HALF_L + 70.0
    for j in range(10):
        yy = -1800.0 + j * 400.0
        boards.append((x, yy, 0.0, -90.0))
        boards.append((-x, yy, 0.0, 90.0))
    for index, (bx, by, bz, yaw) in enumerate(boards):
        spawn_mesh(led_mesh, led_mat, (bx, by, bz), (0.0, yaw, 0.0), "LED_%d" % index)


def place_props(meshes, materials):
    spawn_mesh(meshes["dugout"], materials["dugout"], (-700.0, -(PITCH_HALF_W + 95.0), 0.0), (0.0, 0.0, 0.0), "Stadium_Dugout_Cat", "BlockAll")
    spawn_mesh(meshes["dugout"], materials["dugout"], (700.0, -(PITCH_HALF_W + 95.0), 0.0), (0.0, 0.0, 0.0), "Stadium_Dugout_Duck", "BlockAll")
    spawn_mesh(meshes["tunnel"], materials["wall"], (0.0, -(FIRST_NORTH_Y + 220.0), 0.0), (0.0, 0.0, 0.0), "Stadium_Tunnel", "BlockAll")
    corners = (
        (PITCH_HALF_L, PITCH_HALF_W, 0.0),
        (PITCH_HALF_L, -PITCH_HALF_W, 90.0),
        (-PITCH_HALF_L, PITCH_HALF_W, -90.0),
        (-PITCH_HALF_L, -PITCH_HALF_W, 180.0),
    )
    for index, (x, y, yaw) in enumerate(corners):
        spawn_mesh(meshes["flag"], materials["flag"], (x, y, 0.0), (0.0, yaw, 0.0), "Stadium_CornerFlag_%d" % index)
    for i, x in enumerate((-2800.0, -2500.0, 2500.0, 2800.0)):
        spawn_mesh(meshes["photo"], materials["photo"], (x, PITCH_HALF_W + 90.0, 0.0), (0.0, 180.0, 0.0), "Stadium_Photographer_N%d" % i)
        spawn_mesh(meshes["photo"], materials["photo"], (x, -(PITCH_HALF_W + 90.0), 0.0), (0.0, 0.0, 0.0), "Stadium_Photographer_S%d" % i)
    spawn_mesh(meshes["score"], materials["score"], (0.0, WALL_Y - 120.0, 1500.0), (0.0, 180.0, 0.0), "Stadium_Scoreboard")
    banners = (
        ((-1800.0, FIRST_NORTH_Y + 520.0, 620.0), 0.0, materials["banner_cat"]),
        ((1800.0, FIRST_NORTH_Y + 520.0, 620.0), 0.0, materials["banner_duck"]),
        ((-1800.0, -(FIRST_NORTH_Y + 520.0), 620.0), 180.0, materials["banner_cat"]),
        ((1800.0, -(FIRST_NORTH_Y + 520.0), 620.0), 180.0, materials["banner_duck"]),
        ((FIRST_EAST_X + 520.0, 0.0, 620.0), -90.0, materials["banner_cat"]),
        ((-(FIRST_EAST_X + 520.0), 0.0, 620.0), 90.0, materials["banner_duck"]),
    )
    for index, (loc, yaw, mat) in enumerate(banners):
        spawn_mesh(meshes["banner"], mat, loc, (0.0, yaw, 0.0), "Stadium_Banner_%d" % index)


def place_flood_rigs(rig_mesh, lamp_mat, steel_mat):
    rigs = (
        ((0.0, ROOF_INNER_Y + 40.0, ROOF_Z - 50.0), 180.0),
        ((0.0, -(ROOF_INNER_Y + 40.0), ROOF_Z - 50.0), 0.0),
        ((ROOF_INNER_X + 40.0, 0.0, ROOF_Z - 50.0), -90.0),
        ((-(ROOF_INNER_X + 40.0), 0.0, ROOF_Z - 50.0), 90.0),
        ((ROOF_INNER_X - 200.0, ROOF_INNER_Y - 200.0, ROOF_Z - 50.0), 225.0),
        ((ROOF_INNER_X - 200.0, -(ROOF_INNER_Y - 200.0), ROOF_Z - 50.0), 135.0),
        ((-(ROOF_INNER_X - 200.0), ROOF_INNER_Y - 200.0, ROOF_Z - 50.0), -45.0),
        ((-(ROOF_INNER_X - 200.0), -(ROOF_INNER_Y - 200.0), ROOF_Z - 50.0), 45.0),
    )
    for index, (loc, yaw) in enumerate(rigs):
        spawn_mesh(rig_mesh, steel_mat, loc, (0.0, yaw, 0.0), "Stadium_FloodRig_%d" % index)
        lamp = spawn_mesh(rig_mesh, lamp_mat, (loc[0], loc[1], loc[2] - 12.0), (0.0, yaw, 0.0), "Stadium_FloodLamp_%d" % index)
        lamp.static_mesh_component.set_collision_profile_name("NoCollision")
        light = spawn(unreal.SpotLight, loc, (-70.0, yaw, 0.0), "Night_Flood_%d" % index)
        comp = light.get_component_by_class(unreal.SpotLightComponent)
        setp(comp, "intensity", 0.0)
        setp(comp, "attenuation_radius", 9000.0)
        setp(comp, "inner_cone_angle", 18.0)
        setp(comp, "outer_cone_angle", 38.0)
        setp(comp, "cast_shadows", True)
        setp(comp, "mobility", unreal.ComponentMobility.MOVABLE)
        try:
            setp(comp, "use_temperature", True)
            setp(comp, "temperature", 5200.0)
        except Exception:
            pass
        light.set_actor_hidden_in_game(True)
        try:
            comp.set_editor_property("affects_world", False)
        except Exception:
            pass


def hide_horizon_ground():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        if actor.get_actor_label() != "Ground":
            continue
        actor.set_actor_hidden_in_game(True)
        for comp in actor.get_components_by_class(unreal.PrimitiveComponent):
            try:
                comp.set_visibility(False, True)
            except Exception:
                pass
        log("hid Ground in-game")
        return


def place_night_look():
    moon = spawn(unreal.DirectionalLight, (0.0, 0.0, 900.0), (-50.0, -30.0, 0.0), "Night_Moon")
    light = moon.get_component_by_class(unreal.DirectionalLightComponent)
    setp(light, "intensity", 0.0)
    setp(light, "mobility", unreal.ComponentMobility.MOVABLE)
    setp(light, "atmosphere_sun_light", False)
    setp(light, "cast_shadows", False)
    try:
        setp(light, "affects_world", False)
    except Exception:
        pass
    moon.set_actor_hidden_in_game(True)
    volume = spawn(unreal.PostProcessVolume, (0.0, 0.0, 220.0), label="Night_PostProcess")
    setp(volume, "unbound", False)
    setp(volume, "enabled", False)
    settings = volume.get_editor_property("settings")
    setp(settings, "override_bloom_intensity", True)
    setp(settings, "bloom_intensity", 0.55)
    setp(settings, "override_auto_exposure_min_brightness", True)
    setp(settings, "auto_exposure_min_brightness", 1.2)
    setp(settings, "override_auto_exposure_max_brightness", True)
    setp(settings, "auto_exposure_max_brightness", 1.2)
    setp(volume, "settings", settings)
    volume.set_actor_hidden_in_game(True)
    log("night look actors placed (hidden until a night capture)")


def save_all(paths):
    assert_art_level()
    for path in paths:
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            if not unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False):
                log("WARNING asset save returned false for " + path)
    saved = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).save_current_level()
    log("save L_Match_Art returned %s" % saved)
    if saved is False:
        fail("L_Match_Art.umap was not saved")
    assert_art_level()


def validate():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    labels = {actor.get_actor_label(): actor for actor in eas.get_all_level_actors()}
    required = (
        "Pitch", "Goal_NegX", "Goal_PosX", "Stadium_Bowl", "Stadium_Roof",
        "Stadium_Dugout_Cat", "Stadium_Tunnel", "Stadium_Scoreboard",
        "CrowdFill_Bowl", "Night_Moon", "Night_PostProcess", "Stadium_FloodRig_0",
        "LED_0", "Stadium_CornerFlag_0", "Stadium_Photographer_N0",
    )
    for name in required:
        if name not in labels:
            fail("missing actor " + name)
    crowd = labels["CrowdFill_Bowl"].get_component_by_class(unreal.HierarchicalInstancedStaticMeshComponent)
    count = crowd.get_instance_count() if crowd else 0
    log("crowd fill count %s" % count)
    if count < 1500:
        fail("crowd fill is too sparse: %s" % count)
    leds = [name for name in labels if name.startswith("LED_")]
    if len(leds) < 40:
        fail("LED board count %s" % len(leds))
    log("VALIDATION_OK")


def main():
    os.makedirs(SRC_DIR, exist_ok=True)
    log("build start")
    unreal.EditorAssetLibrary.make_directory(STADIUM_DIR)
    load_level()
    clear_previous()
    hide_blockout_stands()

    led_png = os.path.join(SRC_DIR, "T_LedBoard.png")
    score_png = os.path.join(SRC_DIR, "T_Scoreboard.png")
    build_led_texture(led_png)
    build_scoreboard_texture(score_png)
    led_tex = import_texture(led_png, STADIUM_DIR, "T_LedBoard", wrap=True)
    score_tex = import_texture(score_png, STADIUM_DIR, "T_Scoreboard", wrap=False)

    concrete = unreal.EditorAssetLibrary.load_asset(STADIUM_DIR + "/M_Concrete")
    steel = unreal.EditorAssetLibrary.load_asset(STADIUM_DIR + "/M_Floodlight")
    lamp = unreal.EditorAssetLibrary.load_asset(STADIUM_DIR + "/M_FloodlightLamp")
    if not concrete or not steel:
        fail("P3 stadium materials missing")

    m_roof = make_constant_material("M_StadiumRoof", STADIUM_DIR, (0.08, 0.09, 0.10), 0.42, metallic=0.65)
    m_seat = make_constant_material("M_StadiumSeat", STADIUM_DIR, (0.55, 0.08, 0.10), 0.62)
    mi_seats = (
        make_instance("MI_Seat_CatRed", STADIUM_DIR, m_seat),
        make_instance("MI_Seat_CatWhite", STADIUM_DIR, m_seat),
        make_instance("MI_Seat_DuckGreen", STADIUM_DIR, m_seat),
        make_instance("MI_Seat_DuckBrown", STADIUM_DIR, m_seat),
    )
    seat_colors = (
        unreal.LinearColor(0.62, 0.05, 0.07, 1.0),
        unreal.LinearColor(0.86, 0.86, 0.82, 1.0),
        unreal.LinearColor(0.05, 0.38, 0.10, 1.0),
        unreal.LinearColor(0.32, 0.16, 0.06, 1.0),
    )
    for mi, color in zip(mi_seats, seat_colors):
        try:
            unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(mi, "SeatColor", color)
        except Exception:
            pass
        try:
            unreal.MaterialEditingLibrary.update_material_instance(mi)
        except Exception:
            pass
    # Parent seat material has no parameter; bake team colour into dedicated materials instead.
    seat_mats = (
        make_constant_material("M_Seat_CatRed", STADIUM_DIR, (0.62, 0.05, 0.07), 0.62),
        make_constant_material("M_Seat_CatWhite", STADIUM_DIR, (0.86, 0.86, 0.82), 0.55),
        make_constant_material("M_Seat_DuckGreen", STADIUM_DIR, (0.05, 0.38, 0.10), 0.62),
        make_constant_material("M_Seat_DuckBrown", STADIUM_DIR, (0.32, 0.16, 0.06), 0.62),
    )
    m_led = make_textured_material("M_LedBoard", STADIUM_DIR, led_tex, roughness=0.28, emissive=True, emissive_scale=0.32, panner=True)
    m_score = make_textured_material("M_Scoreboard", STADIUM_DIR, score_tex, roughness=0.3, emissive=True, emissive_scale=0.45, panner=False)
    m_dugout = make_constant_material("M_Dugout", STADIUM_DIR, (0.12, 0.13, 0.15), 0.5, metallic=0.2)
    m_flag = make_constant_material("M_CornerFlag", STADIUM_DIR, (0.92, 0.82, 0.12), 0.45, two_sided=True)
    m_photo = make_constant_material("M_Photographer", STADIUM_DIR, (0.08, 0.08, 0.09), 0.55)
    m_banner_cat = make_constant_material("M_Banner_Cat", STADIUM_DIR, (0.70, 0.06, 0.08), 0.7, two_sided=True)
    m_banner_duck = make_constant_material("M_Banner_Duck", STADIUM_DIR, (0.08, 0.42, 0.12), 0.7, two_sided=True)
    m_wall = concrete

    meshes = {
        "bowl": build_bowl_mesh(),
        "roof": build_roof_mesh(),
        "seat": build_seat_mesh(),
        "led": build_led_mesh(),
        "dugout": build_dugout_mesh(),
        "tunnel": build_tunnel_mesh(),
        "flag": build_flag_mesh(),
        "banner": build_banner_mesh(),
        "photo": build_photographer_mesh(),
        "score": build_scoreboard_mesh(),
        "rig": build_flood_rig_mesh(),
    }
    assign_material(meshes["bowl"], m_wall)
    assign_material(meshes["roof"], m_roof)
    assign_material(meshes["seat"], seat_mats[0])
    assign_material(meshes["led"], m_led)
    assign_material(meshes["dugout"], m_dugout)
    assign_material(meshes["tunnel"], m_wall)
    assign_material(meshes["flag"], m_flag)
    assign_material(meshes["banner"], m_banner_cat)
    assign_material(meshes["photo"], m_photo)
    assign_material(meshes["score"], m_score)
    assign_material(meshes["rig"], steel if steel else m_roof)

    spawn_mesh(meshes["bowl"], m_wall, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0), "Stadium_Bowl", "BlockAll")
    spawn_mesh(meshes["roof"], m_roof, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0), "Stadium_Roof")
    place_seats(meshes["seat"], seat_mats)
    place_leds(meshes["led"], m_led)
    place_props(meshes, {
        "dugout": m_dugout, "wall": m_wall, "flag": m_flag, "photo": m_photo,
        "score": m_score, "banner_cat": m_banner_cat, "banner_duck": m_banner_duck,
    })
    place_flood_rigs(meshes["rig"], lamp if lamp else m_roof, steel if steel else m_roof)

    fan_mesh = unreal.EditorAssetLibrary.load_asset(CROWD_MESH)
    fan_mat = unreal.EditorAssetLibrary.load_asset(CROWD_MAT) or unreal.EditorAssetLibrary.load_asset(FAN_MAT_FALLBACK)
    if not fan_mesh:
        fail("SM_DudeFan missing")
    place_crowd(fan_mesh, fan_mat)
    place_night_look()
    # Day exposure + ground visibility: Tools/ue_stadium_polish.py after rebuild.

    owned = [
        STADIUM_DIR + "/SM_StadiumBowl", STADIUM_DIR + "/SM_StadiumRoof", STADIUM_DIR + "/SM_StadiumSeat",
        STADIUM_DIR + "/SM_LedBoard", STADIUM_DIR + "/SM_Dugout", STADIUM_DIR + "/SM_Tunnel",
        STADIUM_DIR + "/SM_CornerFlag", STADIUM_DIR + "/SM_Banner", STADIUM_DIR + "/SM_Photographer",
        STADIUM_DIR + "/SM_Scoreboard", STADIUM_DIR + "/SM_FloodRig",
        STADIUM_DIR + "/T_LedBoard", STADIUM_DIR + "/T_Scoreboard",
        STADIUM_DIR + "/M_StadiumRoof", STADIUM_DIR + "/M_StadiumSeat",
        STADIUM_DIR + "/M_Seat_CatRed", STADIUM_DIR + "/M_Seat_CatWhite",
        STADIUM_DIR + "/M_Seat_DuckGreen", STADIUM_DIR + "/M_Seat_DuckBrown",
        STADIUM_DIR + "/M_LedBoard", STADIUM_DIR + "/M_Scoreboard", STADIUM_DIR + "/M_Dugout",
        STADIUM_DIR + "/M_CornerFlag", STADIUM_DIR + "/M_Photographer",
        STADIUM_DIR + "/M_Banner_Cat", STADIUM_DIR + "/M_Banner_Duck",
        STADIUM_DIR + "/MI_Seat_CatRed", STADIUM_DIR + "/MI_Seat_CatWhite",
        STADIUM_DIR + "/MI_Seat_DuckGreen", STADIUM_DIR + "/MI_Seat_DuckBrown",
    ]
    save_all(owned)
    validate()
    log("BUILD_OK")


if __name__ == "__main__":
    try:
        main()
    except Exception:
        log(traceback.format_exc())
    if os.environ.get("STADIUM_QUIT") == "1":
        log("requesting editor quit")
        try:
            unreal.SystemLibrary.execute_console_command(editor_world(), "QUIT_EDITOR")
        except Exception as exc:
            log("quit failed: %s" % exc)
