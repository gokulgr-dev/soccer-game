"""SEN-169: build the missing combat / confrontation clips ourselves from shots Asmita already delivered (no new Maya request).

Run in the full editor after ue_trim_clips.py with MAYA_MANIFEST=maya_batch3.json (writes AS_Duck_Shove_SH36_RM, AS_Cat_ShovedBack_SH36_RM):
  UnrealEditor.exe SoccerGame.uproject -ExecCmds="py <this file>" -unattended -windowed
Cat and Duck share metahuman_base_skel but not proportions, so a clip of one is retargeted (IK Retargeter) onto the other's body:
  Cat shove          <- Duck SH36 body check            (Duck -> Cat)
  Cat stomp (short)  <- Duck SH26 stomp from standing   (Duck -> Cat)   NB: in SH26 the Duck stomps and the Cat lies (batch 2 notes had it backwards)
  Duck lying reaction <- Cat SH26, the lying Cat        (Cat -> Duck)
  Cat head kick      <- Duck SH10 head kick             (Duck -> Cat)
  Cheetah shoved back <- Cat SH36 knocked-back fall     (Cat -> Cheetah, the existing RTG_MH_to_AS_Cheetah)
Rerun-safe: retargeters and finished clips are kept (MAYA_REIMPORT=1 rebuilds the clips; delete the old .uasset with the editor closed first). Logs "SEN169 retarget done"; BAD lines mean a clip sinks into the floor.
"""
import os

import unreal

EAL = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
SRC, TGT = unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET
RT, MAYA = "/Game/Retarget", "/Game/Animations/Maya"
MESH = {"Cat": "/Game/Cat_Mdl/2N/body_lod0", "Duck": "/Game/MetaHumans/Duck_MH/Body/SKM_Duck_MH_BodyMesh",
        "Cheetah": "/Game/Imported/Maya/Cheetah/Cheetah_SKM"}
POSE, WORLD = unreal.AnimPoseExtensions, unreal.AnimPoseSpaces.WORLD
FPS = 25.0
REBUILD = os.environ.get("MAYA_REIMPORT") == "1"

# (source clip, from, to, new clip name in the target's folder)
JOBS = [
    ("Duck/AS_Duck_Shove_SH36_RM", "Duck", "Cat", "AS_Cat_Shove_SH36_RM"),
    ("Duck/AS_Duck_Stomp_SH26_RM", "Duck", "Cat", "AS_Cat_StompFromDuck_SH26_RM"),
    ("Cat/AS_Cat_Stomp_SH26_RM", "Cat", "Duck", "AS_Duck_LyingHit_SH26_RM"),
    ("Duck/AS_Duck_HeadKick_SH10_RM", "Duck", "Cat", "AS_Cat_HeadKickFromDuck_SH10_RM"),
    ("Cat/AS_Cat_ShovedBack_SH36_RM", "Cat", "Cheetah", "AS_Cheetah_ShovedBack_SH36_RM"),
]


def retargeter(frm, to):
    path = "%s/RTG_MH_%s_to_%s" % (RT, frm, to) if "Cheetah" not in (frm, to) else RT + "/RTG_MH_to_AS_Cheetah"
    if EAL.does_asset_exist(path):
        return unreal.load_asset(path)
    assert "Cheetah" not in (frm, to), "RTG_MH_to_AS_Cheetah is built by ue_cheetah_referee.py"
    ik_src, ik_tgt = unreal.load_asset("%s/IK_MH_%s" % (RT, frm)), unreal.load_asset("%s/IK_MH_%s" % (RT, to))
    rtg = TOOLS.create_asset("RTG_MH_%s_to_%s" % (frm, to), RT, unreal.IKRetargeter, unreal.IKRetargetFactory())
    rc = unreal.IKRetargeterController.get_controller(rtg)
    rc.set_ik_rig(SRC, ik_src)
    rc.set_ik_rig(TGT, ik_tgt)
    rc.set_preview_mesh(SRC, unreal.load_asset(MESH[frm]))
    rc.set_preview_mesh(TGT, unreal.load_asset(MESH[to]))
    rc.add_default_ops()
    rc.assign_ik_rig_to_all_ops(SRC, ik_src)
    rc.assign_ik_rig_to_all_ops(TGT, ik_tgt)
    rc.auto_map_chains(unreal.AutoMapChainType.EXACT, True)
    assert EAL.save_loaded_asset(rtg), "could not save " + path
    return rtg


def floor_report(anim, ch):
    """Lowest toe / hand and the pelvis travel, so a retarget that sinks a limb into the ground is caught without a screenshot."""
    if ch == "Cheetah":
        return "(skeleton differs, not measured)"
    o = unreal.AnimPoseEvaluationOptions()
    o.optional_skeletal_mesh = unreal.load_asset(MESH[ch])
    low, pel = 1e9, []
    for i in range(int(round(anim.get_play_length() * FPS)) + 1):
        p = POSE.get_anim_pose_at_time(anim, min(i / FPS, anim.get_play_length()), o)
        low = min(low, min(POSE.get_bone_pose(p, b, WORLD).translation.z for b in ("ball_l", "ball_r", "hand_l", "hand_r")))
        pel.append(POSE.get_bone_pose(p, "pelvis", WORLD).translation)
    ref = POSE.get_ref_bone_pose(p, "pelvis", WORLD).translation.z
    return "lowest toe/hand z=%.1f cm (pelvis rest %.0f), pelvis travel %.0f cm" % (low, ref, (pel[-1] - pel[0]).length())


for src, frm, to, name in JOBS:
    src_path = "%s/%s" % (MAYA, src)
    assert EAL.does_asset_exist(src_path), "missing %s (run ue_trim_clips.py with MAYA_MANIFEST=maya_batch3.json first)" % src_path
    rtg = retargeter(frm, to)
    dest = "%s/%s" % (MAYA, to)
    final = "%s/%s" % (dest, name)
    if EAL.does_asset_exist(final) and not REBUILD:
        unreal.log("SEN169 %s exists, kept (set MAYA_REIMPORT=1 to rebuild)" % name)
        continue
    assert not EAL.does_asset_exist(final) or EAL.delete_asset(final), "could not delete " + final
    out = unreal.IKRetargetBatchOperation.duplicate_and_retarget(
        [EAL.find_asset_data(src_path)], unreal.load_asset(MESH[frm]), unreal.load_asset(MESH[to]), rtg,
        prefix="TMP_", target_path=dest, include_referenced_assets=False, overwrite_existing_files=True)
    assert len(out) == 1, "retarget of %s gave %d assets" % (src, len(out))
    tmp = str(out[0].package_name)
    assert EAL.rename_asset(tmp, final), "rename %s -> %s failed" % (tmp, final)
    clip = unreal.load_asset(final)
    unreal.AnimationLibrary.set_root_motion_enabled(clip, True)
    assert EAL.save_loaded_asset(clip, only_if_is_dirty=False), "save failed " + final
    unreal.log("SEN169 %s -> %s (%.2fs): %s" % (src, name, clip.get_play_length(), floor_report(clip, to)))
unreal.log("SEN169 retarget done")
