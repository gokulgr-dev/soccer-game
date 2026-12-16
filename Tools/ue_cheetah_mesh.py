"""Cheetah referee, step 1: replace the stand-in box in Cheetah_SKM with the rig's real geometry.

Export first (Maya 2027, rig = male_cheeta_rig_008.ma, the one the shots reference):
  mayapy Tools/maya_export.py <SPLIT_SHOTS>/male_cheeta_rig_008.ma Exports/Rigs --mesh --skin-meshes
Run headless, editor closed:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_cheetah_mesh.py

The mesh is imported onto the EXISTING /Game/Imported/Maya/Cheetah/Cheetah_SKM_Skeleton (never a new one), so every
Cheetah clip stays valid; the reference pose is not updated. Textures were never delivered (they point at David's D: drive),
so materials are not imported: the five material slots keep the Maya names (Body_MT, Decorations_MT, Eye_MT, Eye_Out_MT,
Other_MT) and ue_cheetah_referee.py puts stand-in materials on them.
Logs "CHEETAH mesh ok" on success. Safe to rerun.
"""
import os

import unreal

DEST = "/Game/Imported/Maya/Cheetah"
SKELETON = DEST + "/Cheetah_SKM_Skeleton"
FBX = os.path.join(unreal.Paths.project_dir(), "Exports", "Rigs", "Cheetah", "Cheetah_SKM.fbx")

assert os.path.exists(FBX), "export the Cheetah mesh from Maya first: " + FBX
skeleton = unreal.load_asset(SKELETON)
assert skeleton, SKELETON

ui = unreal.FbxImportUI()
ui.import_as_skeletal = True
ui.import_mesh = True
ui.import_animations = False
ui.import_materials = False
ui.import_textures = False
ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_SKELETAL_MESH
ui.skeleton = skeleton
ui.skeletal_mesh_import_data.set_editor_property("import_morph_targets", False)
ui.skeletal_mesh_import_data.set_editor_property("update_skeleton_reference_pose", False)

task = unreal.AssetImportTask()
task.filename = FBX
task.destination_path = DEST
task.destination_name = "Cheetah_SKM"
task.automated = True
task.replace_existing = True
task.replace_existing_settings = True
task.save = True
task.options = ui
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
unreal.log("CHEETAH imported %s" % list(task.imported_object_paths))

mesh = unreal.load_asset(DEST + "/Cheetah_SKM")
assert mesh.get_editor_property("skeleton").get_path_name().startswith(SKELETON), "mesh is on a new skeleton"
b = mesh.get_bounds()
slots = [str(s.material_slot_name) for s in mesh.get_editor_property("materials")]
unreal.log("CHEETAH bounds origin=%s extent=%s slots=%s" % (b.origin, b.box_extent, slots))
assert b.box_extent.z > 100, "mesh still the 10 cm box"
unreal.log("CHEETAH mesh ok")
