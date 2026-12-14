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
