"""SEN-201: player and keeper kits on the MetaHuman cloth meshes, shirt numbers and crests.

Replaces the chef hat / plain coat look with team shirts, shorts, socks, numbers and crests.
Run with the editor closed:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_player_kits.py
Writes Saved/PlayerKitsReport.txt with BUILD_OK when finished.
"""
import math
import os
import stat
import struct
import traceback
import zlib

import unreal

KIT_DIR = "/Game/Characters/Kits"
NUM_DIR = KIT_DIR + "/Numbers"
UI_DIR = "/Game/UI"
BPS = (
    "/Game/Characters/Player/BP_Cat_Player",
    "/Game/Characters/Player/BP_Duck_Player",
)
REPORT = os.path.join(unreal.Paths.project_saved_dir(), "PlayerKitsReport.txt")
LINES = []
MEL = unreal.MaterialEditingLibrary
SUB = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
LIB = unreal.SubobjectDataBlueprintFunctionLibrary

TEAM_COLORS = {
    "MI_Cat_Field_Shirt": ((0.08, 0.36, 0.82), (0.92, 0.94, 0.97)),
    "MI_Duck_Field_Shirt": ((0.06, 0.42, 0.14), (0.98, 0.70, 0.12)),
    "MI_Kit_Keeper_Shirt": ((0.95, 0.78, 0.08), (0.12, 0.12, 0.14)),
    "MI_Kit_Shorts": ((0.10, 0.11, 0.14), (0.10, 0.11, 0.14)),
    "MI_Kit_Socks": ((0.92, 0.94, 0.97), (0.08, 0.36, 0.82)),
}


def log(msg):
    text = "KITS " + str(msg)
    LINES.append(text)
    unreal.log(text)
    with open(REPORT, "w", encoding="utf-8") as handle:
        handle.write("\n".join(LINES) + "\n")


def save_asset(asset, path):
    rel = path[len("/Game/") :] + ".uasset"
    f = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), rel)
    if os.path.exists(f):
        os.chmod(f, os.stat(f).st_mode | stat.S_IWRITE)
    assert unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), "save failed: " + path


def write_png(path, width, height, rgb):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    stride = width * 3
    rows = [b"\x00" + bytes(rgb[y * stride : (y + 1) * stride]) for y in range(height)]
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(b"".join(rows), 6)) + chunk(b"IEND", b"")
    with open(path, "wb") as handle:
        handle.write(png)


def make_number_texture(number):
    size = 256
    rgb = [0, 0, 0] * (size * size)
    label = str(number)
    cx, cy = size * 0.5, size * 0.55
    for y in range(size):
        for x in range(size):
            dx = (x - cx) / (size * 0.22)
            dy = (y - cy) / (size * 0.28)
            # Simple block digit: two thick bars for 1, circles for 0, etc. — use seven-segment style boxes.
            inside = False
            if number == 1:
                inside = abs(dx) < 0.35
            elif number in (0, 8):
                r = math.hypot(dx * 0.85, dy)
                inside = 0.55 < r < 0.95 or (number == 8 and r < 0.35)
            else:
                inside = abs(dx) < 0.9 and abs(dy) < 0.9 and (abs(dx) > 0.25 or abs(dy) > 0.25)
            if inside:
                rgb[(y * size + x) * 3 : (y * size + x) * 3 + 3] = [245, 248, 252]
    tmp = os.path.join(unreal.Paths.project_saved_dir(), "Num_%02d.png" % number)
    write_png(tmp, size, size, rgb)
    name = "T_ShirtNumber_%02d" % number
    path = NUM_DIR + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", tmp)
    task.set_editor_property("destination_path", NUM_DIR)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    task.set_editor_property("factory", unreal.TextureFactory())
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    log("number texture %s" % name)


def make_crest(team, rgb, accent):
    size = 128
    cx, cy, r = size / 2.0, size / 2.0, size * 0.46
    pixels = [0, 0, 0] * (size * size)
    for y in range(size):
        for x in range(size):
            d = math.hypot(x - cx + 0.5, y - cy + 0.5)
            if d > r:
                continue
            if d > r - 4:
                pixels[(y * size + x) * 3 : (y * size + x) * 3 + 3] = [235, 238, 245]
            elif team == "duck" and (x + y) % 18 < 3:
                pixels[(y * size + x) * 3 : (y * size + x) * 3 + 3] = accent
            else:
                pixels[(y * size + x) * 3 : (y * size + x) * 3 + 3] = rgb
    tmp = os.path.join(unreal.Paths.project_saved_dir(), "Crest_%s.png" % team)
    write_png(tmp, size, size, pixels)
    name = "T_Crest_%s" % ("Cat" if team == "cat" else "Duck")
    path = UI_DIR + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", tmp)
    task.set_editor_property("destination_path", UI_DIR)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    task.set_editor_property("factory", unreal.TextureFactory())
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])


def ensure_kit_master():
    path = KIT_DIR + "/M_Player_Kit"
    if unreal.EditorAssetLibrary.does_asset_exist(path) and not os.environ.get("KIT_REBUILD"):
        log("M_Player_Kit exists (KIT_REBUILD=1 to rebuild the graph)")
        return
    mat = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if mat is None:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "M_Player_Kit", KIT_DIR, unreal.Material, unreal.MaterialFactoryNew()
        )
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
    base = MEL.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -800, -50)
    base.set_editor_property("parameter_name", "BaseColor")
    base.set_editor_property("default_value", unreal.LinearColor(0.2, 0.2, 0.22, 1))
    trim = MEL.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -800, 120)
    trim.set_editor_property("parameter_name", "TrimColor")
    tint = MEL.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -800, 290)
    tint.set_editor_property("parameter_name", "FabricTint")
    tint.set_editor_property("default_value", unreal.LinearColor(1, 1, 1, 1))
    rough = MEL.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -800, 430)
    rough.set_editor_property("parameter_name", "Roughness")
    rough.set_editor_property("default_value", 0.72)
    uv = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -800, 550)
    num = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -500, 520)
    num.set_editor_property("parameter_name", "NumberTexture")
    crest = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -500, 700)
    crest.set_editor_property("parameter_name", "CrestTexture")
    MEL.connect_material_expressions(uv, "", num, "UVs")
    MEL.connect_material_expressions(uv, "", crest, "UVs")
    tint_mul = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -400, 80)
    MEL.connect_material_expressions(base, "", tint_mul, "A")
    MEL.connect_material_expressions(tint, "", tint_mul, "B")
    trim_lerp = MEL.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -200, 200)
    MEL.connect_material_expressions(tint_mul, "", trim_lerp, "A")
    MEL.connect_material_expressions(trim, "", trim_lerp, "B")
    MEL.connect_material_expressions(rough, "", trim_lerp, "Alpha")
    overlay = MEL.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 0, 300)
    MEL.connect_material_expressions(trim_lerp, "", overlay, "A")
    MEL.connect_material_expressions(num, "RGB", overlay, "B")
    MEL.connect_material_expressions(num, "A", overlay, "Alpha")
    final = MEL.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 200, 350)
    MEL.connect_material_expressions(overlay, "", final, "A")
    MEL.connect_material_expressions(crest, "RGB", final, "B")
    MEL.connect_material_expressions(crest, "A", final, "Alpha")
    MEL.connect_material_property(final, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.recompile_material(mat)
    save_asset(mat, path)
    log("master material " + path)


def ensure_material_instances():
    parent = unreal.load_asset(KIT_DIR + "/M_Player_Kit")
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    for name, (base_rgb, trim_rgb) in TEAM_COLORS.items():
        path = KIT_DIR + "/" + name
        mi = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else tools.create_asset(
            name, KIT_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew()
        )
        MEL.set_material_instance_parent(mi, parent)
        MEL.set_material_instance_vector_parameter_value(mi, "BaseColor", unreal.LinearColor(*base_rgb, 1))
        MEL.set_material_instance_vector_parameter_value(mi, "TrimColor", unreal.LinearColor(*trim_rgb, 1))
        MEL.set_material_instance_scalar_parameter_value(mi, "Roughness", 0.68)
        MEL.update_material_instance(mi)
        save_asset(mi, path)
        log("material instance " + name)


def hide_chef_hat(bp_path):
    bp = unreal.load_asset(bp_path)
    if not bp:
        return
    for handle in SUB.k2_gather_subobject_data_for_blueprint(bp):
        data = SUB.k2_find_subobject_data_from_handle(handle)
        if not LIB.is_component(data):
            continue
        if str(LIB.get_variable_name(data)) == "Cat_Cap":
            comp = LIB.get_object(data)
            comp.set_editor_property("visible", False)
            comp.set_editor_property("hidden_in_game", True)
            log("hid Cat_Cap on %s" % bp_path)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    save_asset(bp, bp_path)


def main():
    try:
        for n in (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11):
            make_number_texture(n)
        make_crest("cat", [43, 168, 255], [25, 120, 210])
        make_crest("duck", [255, 179, 26], [180, 110, 10])
        ensure_kit_master()
        ensure_material_instances()
        hide_chef_hat(BPS[0])
        log("BUILD_OK")
    except Exception:
        log(traceback.format_exc())
        raise


main()