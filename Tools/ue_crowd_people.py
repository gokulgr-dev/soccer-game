"""Bring the people of the stands and their seat in (last step of Tools/blender_crowd_motion.py).

Needs a real editor session (StaticMeshEditorSubsystem does not exist in the commandlet):
  UnrealEditor.exe SoccerGame.uproject -nullrhi -nosplash -unattended -nosound -ExecCmds="py C:/Projects/soccer-game/Tools/ue_crowd_people.py"
Makes /Game/Gameplay/Crowd/SM_Fan_* and SM_FanSeat. Full-precision UVs matter on every LOD: UV1..3 carry bone numbers and weights.
"""
import json
import os
import traceback

import unreal

DIR = "/Game/Gameplay/Crowd"
WORK = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Saved", "CrowdWork", "out", "people")
# How much of the picture's height the bounds fill where the next one takes over: a fan is then about 500, 240 and 85 pixels tall in 1080p.
# Unreal adds the 250 cm the material may move a point to his radius of 195 cm, so the numbers look 2.3 times too big.
FAN_SCREEN, SEAT_SCREEN = [2.5, 2.30, 1.10, 0.40], [1.0, 0.13]


def path_of(name, lod):
    return os.path.abspath(os.path.join(WORK, "%s_LOD%d.fbx" % (name, lod))).replace("\\", "/")


def bring(sub, name, lods, material, screen, grow):
    ui = unreal.FbxImportUI()
    for key, value in (("import_mesh", True), ("import_as_skeletal", False), ("import_animations", False), ("import_materials", False), ("import_textures", False),
                       ("automated_import_should_detect_type", False), ("mesh_type_to_import", unreal.FBXImportType.FBXIT_STATIC_MESH)):
        ui.set_editor_property(key, value)
    for key, value in (("combine_meshes", True), ("generate_lightmap_u_vs", False), ("auto_generate_collision", False),
                       ("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS), ("vertex_color_import_option", unreal.VertexColorImportOption.REPLACE)):
        ui.static_mesh_import_data.set_editor_property(key, value)
    task = unreal.AssetImportTask()
    for key, value in (("filename", path_of(name, 0)), ("destination_path", DIR), ("destination_name", name), ("replace_existing", True),
                       ("automated", True), ("save", False), ("options", ui)):
        task.set_editor_property(key, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    mesh = unreal.load_asset(DIR + "/" + name)
    if mesh is None:
        raise RuntimeError(name + " did not import")
    sub.remove_lods(mesh)
    for lod in range(1, lods):
        if sub.import_lod(mesh, lod, path_of(name, lod)) != lod:
            raise RuntimeError("%s LOD%d did not import" % (name, lod))
    for lod in range(lods):
        build = sub.get_lod_build_settings(mesh, lod)
        for key, value in (("use_full_precision_u_vs", True), ("recompute_normals", False), ("generate_lightmap_u_vs", False), ("remove_degenerates", False)):
            build.set_editor_property(key, value)
        sub.set_lod_build_settings(mesh, lod, build)
    sub.set_lod_screen_sizes(mesh, screen)
    mesh.set_editor_property("static_materials", [unreal.StaticMaterial(unreal.load_asset(DIR + "/" + material), "Fan")])
    mesh.set_editor_property("positive_bounds_extension", unreal.Vector(*grow))
    mesh.set_editor_property("negative_bounds_extension", unreal.Vector(*grow))
    unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
    unreal.log("CROWDPEOPLE %s triangles %s uvs %d colours %s box %s" % (name, [mesh.get_num_triangles(i) for i in range(sub.get_lod_count(mesh))], sub.get_num_uv_channels(mesh, 0),
                                                                          sub.has_vertex_colors(mesh), mesh.get_bounding_box()))


def main():
    with open(os.path.join(WORK, "people.json"), encoding="utf-8") as handle:
        meta = json.load(handle)
    sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    for name in meta["people"]:
        bring(sub, "SM_Fan_" + name, meta["lods"], "M_CrowdFan", FAN_SCREEN, (10, 60, 50))
    bring(sub, "SM_FanSeat", 2, "M_FanSeat", SEAT_SCREEN, (0, 0, 0))
    unreal.log("CROWDPEOPLE done")


try:
    main()
except Exception:
    unreal.log_error("CROWDPEOPLE " + traceback.format_exc())
unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")
