"""Cheetah referee, step 2: retarget the referee's animation set onto the Cheetah skeleton.

Run headless, editor closed, after Tools/ue_cheetah_mesh.py:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_cheetah_referee.py

What it makes (all under /Game/Characters/Referee/Cheetah, prefix Cheetah_):
  /Game/Retarget/RTG_MH_to_AS_Cheetah   MetaHuman (Cat body) -> AdvancedSkeleton Cheetah, the reverse of RTG_AS_to_MH_Cheetah
  Cheetah_ABP_SoccerPlayer              the player's anim graph on the Cheetah skeleton (USoccerAnimInstance parent kept)
  Cheetah_BS_Cat_Locomotion + clips     the locomotion set the referee used as a Cat copy, retargeted
  Cheetah_AM_Referee_ArgueMaya, Cheetah_AM_Cat_ShovedBack, Cheetah_AS_Cheetah_ShowCard_SH29/SH30_RM   what the referee plays
Rerun-safe: the retargeter is reused and the retargeted assets are overwritten. Logs "CHEETAH retarget done".
"""
import unreal

EAL = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
SRC, TGT = unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET
OUT = "/Game/Characters/Referee/Cheetah"
CAT_BODY = "/Game/Cat_Mdl/2N/body_lod0"
CHEETAH = "/Game/Imported/Maya/Cheetah/Cheetah_SKM"
ASSETS = [
    "/Game/Characters/Animation/ABP_SoccerPlayer",
    "/Game/Characters/Locomotion/BS_Cat_Locomotion",
    # SH29 raises the card arm and SH30 lowers it (SH29 ends at the wrist height SH30 starts at): ue_cheetah_blueprint.py joins them.
    "/Game/Animations/Maya/Cheetah/AS_Cheetah_ShowCard_SH29_RM",
    "/Game/Animations/Maya/Cheetah/AS_Cheetah_ShowCard_SH30_RM",
    "/Game/Characters/Referee/AM_Referee_ArgueMaya",
    "/Game/Characters/Montages/AM_Cat_ShovedBack",
]


def retargeter():
    path = "/Game/Retarget/RTG_MH_to_AS_Cheetah"
    if EAL.does_asset_exist(path):
        return unreal.load_asset(path)
    ik_mh = unreal.load_asset("/Game/Retarget/IK_MH_Cheetah")
    ik_as = unreal.load_asset("/Game/Retarget/IK_AS_Cheetah")
    rtg = TOOLS.create_asset("RTG_MH_to_AS_Cheetah", "/Game/Retarget", unreal.IKRetargeter, unreal.IKRetargetFactory())
    rc = unreal.IKRetargeterController.get_controller(rtg)
    rc.set_ik_rig(SRC, ik_mh)
    rc.set_ik_rig(TGT, ik_as)
    rc.set_preview_mesh(SRC, unreal.load_asset(CAT_BODY))
    rc.set_preview_mesh(TGT, unreal.load_asset(CHEETAH))
    rc.add_default_ops()
    rc.assign_ik_rig_to_all_ops(SRC, ik_mh)
    rc.assign_ik_rig_to_all_ops(TGT, ik_as)
    rc.auto_map_chains(unreal.AutoMapChainType.EXACT, True)
    rc.auto_align_all_bones(TGT)  # the Cheetah bind pose is a T, the MetaHuman's an A
    mapping = {str(c.chain_name): str(rc.get_source_chain(c.chain_name)) for c in unreal.IKRigController.get_controller(ik_as).get_retarget_chains()}
    unreal.log("CHEETAH mapping (Cheetah chain -> MetaHuman chain): %s" % mapping)
    assert EAL.save_loaded_asset(rtg), "could not save " + path
    return rtg


rtg = retargeter()
for p in ASSETS:
    assert EAL.does_asset_exist(p), "missing " + p
out = unreal.IKRetargetBatchOperation.duplicate_and_retarget(
    [EAL.find_asset_data(p) for p in ASSETS], unreal.load_asset(CAT_BODY), unreal.load_asset(CHEETAH), rtg,
    prefix="Cheetah_", target_path=OUT, include_referenced_assets=True, overwrite_existing_files=True)
for o in out:
    EAL.save_asset(str(o.package_name))
    unreal.log("CHEETAH retargeted -> %s (%s)" % (o.package_name, o.asset_class_path.asset_name))
# The batch compiles the retargeted anim Blueprint but neither returns nor saves it: save it ourselves.
abp_path = OUT + "/Cheetah_ABP_SoccerPlayer"
abp = unreal.load_asset(abp_path)
assert abp, "the batch did not make " + abp_path
assert EAL.save_loaded_asset(abp, only_if_is_dirty=False), "could not save " + abp_path
sk = abp.get_editor_property("target_skeleton")
assert "Cheetah_SKM_Skeleton" in sk.get_path_name(), "ABP is on %s, not the Cheetah skeleton" % sk.get_path_name()
unreal.log("CHEETAH retarget done: %d assets + %s on %s" % (len(out), abp_path, sk.get_name()))
