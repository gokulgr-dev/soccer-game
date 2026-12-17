"""Attach LOD1/LOD2 to /Game/Crowd/Dude/SM_DudeFan from Saved/CrowdWork/out/SM_DudeFan_LOD*.fbx.

Needs a real editor session (StaticMeshEditorSubsystem does not exist in the commandlet):
  UnrealEditor.exe SoccerGame.uproject -nullrhi -nosplash -unattended -nosound -ExecCmds="py C:/Projects/soccer-game/Tools/ue_crowd_lods.py"
Run Tools/ue_crowd_vat.py first. Full-precision UVs matter on every LOD: UV1 carries the VAT vertex index.
"""
import os

import unreal

WORK = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Saved", "CrowdWork", "out")
MESH = "/Game/Crowd/Dude/SM_DudeFan"
SCREEN_SIZES = [0.25, 0.08, 0.025]


def main():
    mesh = unreal.load_asset(MESH)
    sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    sub.remove_lods(mesh)  # start again from LOD0 so a re-run does not stack LODs
    for level in (1, 2):
        path = os.path.abspath(os.path.join(WORK, "SM_DudeFan_LOD%d.fbx" % level)).replace("\\", "/")
        got = sub.import_lod(mesh, level, path)
        assert got == level, "LOD%d import returned %s" % (level, got)
    for lod in range(3):
        settings = sub.get_lod_build_settings(mesh, lod)
        settings.set_editor_property("use_full_precision_u_vs", True)
        settings.set_editor_property("recompute_normals", False)
        sub.set_lod_build_settings(mesh, lod, settings)
    sub.set_lod_screen_sizes(mesh, SCREEN_SIZES)
    unreal.log("CROWDLODS triangles %s" % [mesh.get_num_triangles(i) for i in range(sub.get_lod_count(mesh))])
    unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
    unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


main()
