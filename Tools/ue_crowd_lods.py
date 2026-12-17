"""Attach LOD1/LOD2 to /Game/Crowd/Dude/SM_DudeFan from Saved/CrowdWork/out/SM_DudeFan_LOD*.fbx.

Needs a real editor session (StaticMeshEditorSubsystem does not exist in the commandlet):
  UnrealEditor.exe SoccerGame.uproject -nullrhi -nosplash -unattended -nosound -ExecCmds="py C:/Projects/soccer-game/Tools/ue_crowd_lods.py"
Run Tools/ue_crowd_vat.py first. Full-precision UVs matter on every LOD: UV1 carries the VAT vertex index.
"""
import os

import unreal

WORK = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Saved", "CrowdWork", "out")
MESH = "/Game/Crowd/Dude/SM_DudeFan"
SCREEN_SIZES = [1.0, 0.30, 0.10]  # the mesh bounds are extended by 150 cm for the VAT, so they read large: switch early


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
        settings.set_editor_property("generate_lightmap_u_vs", False)  # the default writes lightmap UVs over UV1, which holds the VAT vertex index
        sub.set_lod_build_settings(mesh, lod, settings)
    ok = sub.set_lod_screen_sizes(mesh, SCREEN_SIZES)
    unreal.log("CROWDLODS set screen sizes -> %s, now %s" % (ok, sub.get_lod_screen_sizes(mesh)))
    unreal.log("CROWDLODS triangles %s" % [mesh.get_num_triangles(i) for i in range(sub.get_lod_count(mesh))])
    unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
    unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


main()
