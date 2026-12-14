"""SEN-109: give the single-LOD Cat/Duck meshes LOD1-3 so AI players can run on a forced LOD.

Every Cat mesh and the Duck fur and cloths had one LOD (43.7M triangles per frame in a 5v5 match, see the SEN-109 baseline).
Each extra LOD is the LOD0 triangles simplified with Geometry Script, written back with the skin weights.
Skips meshes that already have more than one LOD (Duck body and face come with 4 and 8).

Run (editor closed):
  UnrealEditor-Cmd.exe C:/Projects/soccer-game/SoccerGame.uproject -run=pythonscript -script=C:/Projects/soccer-game/Tools/ue_perf_lods.py -unattended
Env PERF_LODS_DRY_RUN=1 only reports. Rerun is safe.
"""
import os
import stat

import unreal

MESHES = [
    "/Game/Cat_Mdl/2N/body_lod0",
    "/Game/Cat_Mdl/2N/head_lod0",
    "/Game/Cat_Mdl/Cloths/Cat_Cloths_Body_Bind",
    "/Game/Cat_Mdl/Body_Fur/Cat_Hands_Foot_Fur",
    "/Game/Cat_Mdl/Head_Fur/Cat_headfur",
    "/Game/Cat_Mdl/Head_Fur/DarkHair/Cat_headfur-dark",
    "/Game/Cat_Mdl/Tail/cat_tail_fur",
    "/Game/Duck_Mdl/DUCK_WITH_HANDS_WRAPPED/FUR/FUR_Duck_DCC_Skinning",
    "/Game/Duck_Mdl/Cloths/Duck_DCC_For_Cloths-Skinning_NEW",
]
RATIOS = [0.5, 0.25, 0.1]  # LOD1..LOD3 as a share of the LOD0 triangles
MIN_TRIS = 400
DRY_RUN = os.environ.get("PERF_LODS_DRY_RUN") == "1"


def make_writable(path):
    f = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), path[len("/Game/"):] + ".uasset")
    if os.path.exists(f):
        os.chmod(f, os.stat(f).st_mode | stat.S_IWRITE)


def add_lods(path):
    mesh = unreal.load_asset(path)
    assert mesh, "missing " + path
    sub = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
    if sub.get_lod_count(mesh) > 1:
        unreal.log("PERFLOD %s: already has %d LODs, skipped" % (path, sub.get_lod_count(mesh)))
        return False
    read = lambda: unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
        mesh, unreal.DynamicMesh(), unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
    _, outcome = read()
    assert outcome == unreal.GeometryScriptOutcomePins.SUCCESS, "read failed: " + path
    base_tris = read()[0].get_triangle_count()
    unreal.log("PERFLOD %s: LOD0 %d tris" % (path, base_tris))
    if DRY_RUN:
        return False
    make_writable(path)
    for i, ratio in enumerate(RATIOS, start=1):
        dm = read()[0]  # always reduce from LOD0, not from the previous LOD
        target = max(MIN_TRIS, int(base_tris * ratio))
        if target >= base_tris:
            break
        unreal.GeometryScript_MeshSimplification.apply_simplify_to_triangle_count(dm, target, unreal.GeometryScriptSimplifyMeshOptions())
        write_lod = unreal.GeometryScriptMeshWriteLOD()
        write_lod.set_editor_property("lod_index", i)
        _, outcome = unreal.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(
            dm, mesh, unreal.GeometryScriptCopyMeshToAssetOptions(), write_lod)
        assert outcome == unreal.GeometryScriptOutcomePins.SUCCESS, "write LOD%d failed: %s" % (i, path)
        unreal.log("PERFLOD %s: LOD%d %d tris" % (path, i, dm.get_triangle_count()))
    unreal.EditorAssetLibrary.save_loaded_asset(mesh)
    return True


for p in MESHES:
    add_lods(p)
for p in MESHES:
    m = unreal.load_asset(p)
    unreal.log("PERFLOD RESULT %s lods=%d" % (p, unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem).get_lod_count(m)))
