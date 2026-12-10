"""Make the Duck's fur and coat follow the animated Body (SEN-98).

BP_Duck_MH drives Fur and Cloths by leader pose from Body (metahuman_base_skel, 342 bones). Both meshes were
skinned in Maya on the full MetaHuman DCC rig, so part of their weight sits on bones Body doesn't have:
  - FACIAL_* bones (hair, ears, neck): leader pose leaves a missing bone in its rest pose in component space, so
    68% of the head fur and the coat collar stayed put while the body moved ("floating fur", torn collar).
  - CTRL_* / FRM_* rig controls: a skinning mistake, those never move.
  - The Maya face-control board (GUIAnalog_*/GUI2D_* material slots, 9279 triangles, no material) was exported
    into both meshes and hung beside the head in rest pose.
Fix, idempotent: delete the face-control board's triangles, then move every weight on a missing bone to its nearest ancestor that Body has (head, neck_01, ...),
which is the motion it would get anyway, since nothing animates those face bones here; drop rig-control weights
and renormalise. A vertex weighted only to rig controls goes to the nearest ancestor too.
Rerun after any reimport of these meshes from Maya.

Run headless (editor closed):
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_mixamo_skin_fix.py
Set SKIN_FIX_DRY_RUN=1 to report without saving.
"""
import os
import stat

import unreal

LEADER = "/Game/MetaHumans/Duck_MH/Body/SKM_Duck_MH_BodyMesh"
FOLLOWERS = [
    "/Game/Duck_Mdl/DUCK_WITH_HANDS_WRAPPED/FUR/FUR_Duck_DCC_Skinning",
    "/Game/Duck_Mdl/Cloths/Duck_DCC_For_Cloths-Skinning_NEW",
]
DRY_RUN = os.environ.get("SKIN_FIX_DRY_RUN") == "1"
CONTROL_PREFIXES = ("CTRL_", "FRM_")
GUI_PREFIX = "GUI"  # material slots of the exported face-control board


def bone_names(mesh):
    m = unreal.SkinWeightModifier()
    m.set_skeletal_mesh(mesh)
    return {str(b) for b in m.get_all_bone_names()}


def parents(mesh):
    """Bone -> parent bone, read from a throwaway component."""
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    a = eas.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
    c = a.skeletal_mesh_component
    c.set_skinned_asset_and_update(mesh)
    out = {str(c.get_bone_name(i)): str(c.get_parent_bone(c.get_bone_name(i))) for i in range(c.get_num_bones())}
    a.destroy_actor()
    return out


def ancestor_in(bone, parent, keep):
    while bone not in keep:
        bone = parent.get(bone, "None")
        if bone == "None":
            return "root"
    return bone


def make_writable(asset_path):
    rel = asset_path[len("/Game/"):] + ".uasset"
    f = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), rel)
    if os.path.exists(f):
        os.chmod(f, os.stat(f).st_mode | stat.S_IWRITE)


def strip_rig_board(mesh, path):
    """Delete the triangles on the face-control board's material slots (GUI*). One LOD, no morph targets."""
    assert unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem).get_lod_count(mesh) == 1, "LOD0 only: " + path
    slots = [i for i, m in enumerate(mesh.get_editor_property("materials")) if str(m.material_slot_name).startswith(GUI_PREFIX)]
    if not slots:
        return False
    dm, outcome = unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
        mesh, unreal.DynamicMesh(), unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
    assert outcome == unreal.GeometryScriptOutcomePins.SUCCESS, "read failed: " + path
    before = dm.get_triangle_count()
    for i in slots:
        unreal.GeometryScript_Materials.delete_triangles_by_material_id(dm, i)
    if dm.get_triangle_count() == before:
        return False  # already stripped: don't rebuild the mesh
    unreal.GeometryScript_MeshRepair.remove_unused_vertices(dm)
    unreal.log("SKINFIX %s: deleting %d face-board triangles (slots %s)" % (mesh.get_name(), before - dm.get_triangle_count(), slots))
    if DRY_RUN:
        return False
    make_writable(path)
    _, outcome = unreal.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(
        dm, mesh, unreal.GeometryScriptCopyMeshToAssetOptions(), unreal.GeometryScriptMeshWriteLOD())
    assert outcome == unreal.GeometryScriptOutcomePins.SUCCESS, "write failed: " + path
    return True


def fix(path, keep):
    mesh = unreal.load_asset(path)
    stripped = strip_rig_board(mesh, path)
    parent = parents(mesh)
    remap = {b: ancestor_in(b, parent, keep) for b in parent if b not in keep}
    m = unreal.SkinWeightModifier()
    m.set_skeletal_mesh(mesh)
    n, moved, dropped, only_ctrl, changed = m.get_num_vertices(), 0.0, 0.0, 0, 0
    total = 0.0
    targets = {}
    for v in range(n):
        w = {str(b): x for b, x in m.get_vertex_weights(v).items()}
        total += sum(w.values())
        if all(b in keep for b in w):
            continue
        new = {}
        ctrl = sum(x for b, x in w.items() if b not in keep and b.startswith(CONTROL_PREFIXES))
        for b, x in w.items():
            if b in keep:
                new[b] = new.get(b, 0) + x
            elif b.startswith(CONTROL_PREFIXES):
                dropped += x
            else:
                t = remap[b]
                new[t] = new.get(t, 0) + x
                targets[t] = targets.get(t, 0) + x
                moved += x
        if not new:  # rig controls only: fall back to their nearest kept ancestor
            only_ctrl += 1
            for b, x in w.items():
                t = remap[b]
                new[t] = new.get(t, 0) + x
        s = sum(new.values())
        out = {b: 0.0 for b in w if b not in keep}  # set_vertex_weights merges: zero the old bones, pruned below
        out.update({k: x / s for k, x in new.items()})
        m.set_vertex_weights(v, out, False)
        changed += 1
    if changed:
        m.prune_all_weights(0.0001)
        m.normalize_all_weights()
    unreal.log("SKINFIX %s: %d/%d verts changed, moved %.1f%% to %s, dropped %.1f%% rig-control weight, %d control-only verts" % (
        mesh.get_name(), changed, n, 100 * moved / total, sorted(targets, key=targets.get, reverse=True)[:6],
        100 * dropped / total, only_ctrl))
    if DRY_RUN or not (changed or stripped):
        return
    make_writable(path)
    if changed:
        assert m.commit_weights_to_skeletal_mesh(), "commit failed: " + path
    assert unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False), "save failed: " + path
    unreal.log("SKINFIX saved %s" % path)


def main():
    keep = bone_names(unreal.load_asset(LEADER))
    for path in FOLLOWERS:
        fix(path, keep)


main()
