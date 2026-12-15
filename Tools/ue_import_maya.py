"""Import Maya exports (Exports/Rigs/*_SKM.fbx, Exports/Anim/*/*.fbx) into /Game/Imported/Maya/<Rig>/.

Run inside the UE editor. Re-running only imports what is new; set MAYA_REIMPORT=1 in the environment to replace everything.
"""
import glob
import os

import unreal

EXPORTS = os.path.join(unreal.Paths.project_dir(), "Exports")
DEST = "/Game/Imported/Maya"
EAL = unreal.EditorAssetLibrary
REIMPORT = os.environ.get("MAYA_REIMPORT") == "1"


def import_fbx(path, dest, skeleton=None):
    ui = unreal.FbxImportUI()
    ui.import_as_skeletal = True
    ui.import_materials = False
    ui.import_textures = False
    ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_SKELETAL_MESH if skeleton is None else unreal.FBXImportType.FBXIT_ANIMATION
    ui.import_mesh = skeleton is None
    ui.import_animations = skeleton is not None
    if skeleton:
        ui.skeleton = skeleton
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = dest
    task.automated = True
    task.replace_existing = True
    task.save = True
    task.options = ui
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    paths = list(task.imported_object_paths)
    unreal.log("IMPORT %s -> %s" % (os.path.basename(path), paths))
    return paths


for rig_fbx in sorted(glob.glob(os.path.join(EXPORTS, "Rigs", "*", "*_SKM.fbx"))):
    rig = os.path.basename(os.path.dirname(rig_fbx))
    dest = "%s/%s" % (DEST, rig)
    skm = "%s/%s_SKM" % (dest, rig)
    if EAL.does_asset_exist(skm) and not REIMPORT:
        meshes = [unreal.load_asset(skm)]
    else:
        objs = [unreal.load_asset(p) for p in import_fbx(rig_fbx, dest)]
        meshes = [o for o in objs if isinstance(o, unreal.SkeletalMesh)]
    if not meshes:
        unreal.log_error("IMPORT no skeletal mesh from " + rig_fbx)
        continue
    skeleton = meshes[0].skeleton
    for anim_fbx in sorted(glob.glob(os.path.join(EXPORTS, "Anim", rig, "*.fbx"))):
        stem = os.path.splitext(os.path.basename(anim_fbx))[0]
        if EAL.does_asset_exist("%s/Anims/%s" % (dest, stem)) and not REIMPORT:
            continue
        import_fbx(anim_fbx, dest + "/Anims", skeleton)


def import_card():
    """Static card prop: Exports/Props/Card/SM_Card.fbx -> /Game/Props/Card/SM_Card plus the two colour instances."""
    path = os.path.join(EXPORTS, "Props", "Card", "SM_Card.fbx")
    if not os.path.exists(path):
        return
    dest = "/Game/Props/Card"
    for stray in ("YellowCARD", "RedCARD"):
        stray_path = "%s/%s" % (dest, stray)
        if EAL.does_asset_exist(stray_path):
            EAL.delete_asset(stray_path)
    ui = unreal.FbxImportUI()
    ui.import_as_skeletal = False
    ui.import_mesh = True
    ui.import_materials = False
    ui.import_textures = False
    ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = dest
    task.destination_name = "SM_Card"
    task.automated = True
    task.replace_existing = True
    task.save = True
    task.options = ui
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    mesh = unreal.load_asset(dest + "/SM_Card")
    if not isinstance(mesh, unreal.StaticMesh):
        unreal.log_error("CARD import did not produce SM_Card: %s" % task.imported_object_paths)
        return
    parent = unreal.load_asset(dest + "/M_Card")
    if parent is None or REIMPORT:
        parent = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_Card", dest, unreal.Material, unreal.MaterialFactoryNew())
        color = unreal.MaterialEditingLibrary.create_material_expression(parent, unreal.MaterialExpressionVectorParameter, -300, 0)
        color.set_editor_property("parameter_name", "Color")
        color.set_editor_property("default_value", unreal.LinearColor(1, 1, 0, 1))
        unreal.MaterialEditingLibrary.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
        unreal.MaterialEditingLibrary.layout_material_expressions(parent)
        unreal.MaterialEditingLibrary.recompile_material(parent)
        EAL.save_loaded_asset(parent)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    colours = {"MI_Card_Yellow": unreal.LinearColor(1.0, 0.85, 0.0, 1), "MI_Card_Red": unreal.LinearColor(0.85, 0.02, 0.02, 1)}
    instances = {}
    for name, value in colours.items():
        mi = unreal.load_asset("%s/%s" % (dest, name))
        if mi is None:
            mi = tools.create_asset(name, dest, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        unreal.MaterialEditingLibrary.set_material_instance_parent(mi, parent)
        unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(mi, "Color", value)
        EAL.save_loaded_asset(mi)
        instances[name] = mi
    # export_card.py writes yellow first, then red. Slot names from the FBX win when they say so.
    assigned = []
    count = mesh.get_num_sections(0)
    fallback = ["MI_Card_Yellow", "MI_Card_Red"]
    for i in range(count):
        label = ""
        try:
            label = str(mesh.get_editor_property("static_materials")[i].material_slot_name).lower()
        except Exception:
            label = ""
        if "red" in label:
            name = "MI_Card_Red"
        elif "yellow" in label:
            name = "MI_Card_Yellow"
        else:
            name = fallback[min(i, 1)]
        mesh.set_material(i, instances[name])
        assigned.append("%s:%s" % (label or i, name))
    EAL.save_loaded_asset(mesh)
    bounds = mesh.get_bounding_box()
    unreal.log("CARD %s slots=%d assign=%s bounds=%s" % (mesh.get_path_name(), count, assigned, bounds))


import_card()
