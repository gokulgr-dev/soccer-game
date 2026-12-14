"""Create IK Rigs + IK Retargeters (AdvancedSkeleton -> MetaHuman) and retarget the imported Maya clips.

Run inside the UE editor after ue_import_maya.py. Output: /Game/Retarget/ (rigs) and
/Game/Animations/Maya/<Character>/ (retargeted clips on metahuman_base_skel).

Re-running is additive: the IK rigs and retargeter are left alone once they exist, and only clips that
have no retargeted output yet are processed. Set MAYA_REIMPORT=1 in the environment to rebuild everything.
"""
import os

import unreal

RT = "/Game/Retarget"
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
EAL = unreal.EditorAssetLibrary
SRC, TGT = unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET
REBUILD = os.environ.get("MAYA_REIMPORT") == "1"

# Per character: Maya rig folder, MetaHuman body mesh, AdvancedSkeleton chain table.
# Chain names follow UE's MetaHuman auto-chains so exact auto-mapping pairs them; unmatched MH chains (metacarpals) stay unmapped.
CHARACTERS = {
    "Cat": dict(
        maya="/Game/Imported/Maya/Cat",
        mh_body="/Game/Cat_Mdl/2N/body_lod0",
        toes="Toes1",
        neck_end="Neck2_M",
        spine_end="Chest_M",
    ),
    "Duck": dict(
        maya="/Game/Imported/Maya/Duck",
        mh_body="/Game/MetaHumans/Duck_MH/Body/SKM_Duck_MH_BodyMesh",
        toes="Toes",
        neck_end="NeckPart2_M",
        spine_end="Chest_M",
    ),
}
FINGERS = [("Index", "IndexFinger"), ("Middle", "MiddleFinger"), ("Ring", "RingFinger"), ("Pinky", "PinkyFinger"), ("Thumb", "ThumbFinger")]

def get_or_create(name, path, cls, factory):
    """Reuse on rerun: retargeted clips reference these assets, so they cannot be deleted."""
    full = "%s/%s" % (path, name)
    if EAL.does_asset_exist(full):
        return unreal.load_asset(full)
    return ASSET_TOOLS.create_asset(name, path, cls, factory)

def as_chains(c, existing):
    """AdvancedSkeleton chains; fingers only where the rig has them (bone names compared lower-case)."""
    chains = [
        ("Spine", "Spine1_M", c["spine_end"]),
        ("Neck", "Neck_M", c["neck_end"]),
        ("Head", "Head_M", "Head_M"),
    ]
    for side, s in (("Left", "_L"), ("Right", "_R")):
        chains += [
            (side + "Clavicle", "Scapula" + s, "Scapula" + s),
            (side + "Arm", "Shoulder" + s, "Wrist" + s),
            (side + "Leg", "Hip" + s, "Ankle" + s),
            (side + "Foot", c["toes"] + s, c["toes"] + s),
        ]
        for ue, a in FINGERS:
            if (a + "1" + s).lower() in existing:
                chains.append((side + ue, a + "1" + s, a + "3" + s))
    return chains

def setup_retargeter(name, c, maya_mesh, mh_mesh, first_clip):
    """Build the two IK rigs and the retargeter (AS -> MH) for one character; returns the retargeter."""
    existing = {str(n).lower() for n in unreal.AnimationLibrary.get_animation_track_names(first_clip)}

    # Target: MetaHuman body, auto-characterized by UE.
    ik_mh = get_or_create("IK_MH_" + name, RT, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    ctl = unreal.IKRigController.get_controller(ik_mh)
    ctl.set_skeletal_mesh(mh_mesh)
    for ch in list(ctl.get_retarget_chains()):
        ctl.remove_retarget_chain(ch.chain_name)
    assert ctl.apply_auto_generated_retarget_definition(), "MetaHuman template not recognised for " + c["mh_body"]
    unreal.log("RTG %s MH chains: %s" % (name, [str(ch.chain_name) for ch in ctl.get_retarget_chains()]))

    # Source: AdvancedSkeleton rig, chains by hand.
    ik_as = get_or_create("IK_AS_" + name, RT, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    ctl = unreal.IKRigController.get_controller(ik_as)
    ctl.set_skeletal_mesh(maya_mesh)
    for ch in list(ctl.get_retarget_chains()):
        ctl.remove_retarget_chain(ch.chain_name)
    ctl.set_retarget_root("Root_M")
    for chain, start, end in as_chains(c, existing):
        ctl.add_retarget_chain(chain, start, end, "")
    unreal.log("RTG %s AS chains: %s" % (name, [str(ch.chain_name) for ch in ctl.get_retarget_chains()]))

    rtg = get_or_create("RTG_AS_to_MH_" + name, RT, unreal.IKRetargeter, unreal.IKRetargetFactory())
    rc = unreal.IKRetargeterController.get_controller(rtg)
    rc.set_ik_rig(SRC, ik_as)
    rc.set_ik_rig(TGT, ik_mh)
    rc.set_preview_mesh(SRC, maya_mesh)
    rc.set_preview_mesh(TGT, mh_mesh)
    rc.add_default_ops()
    rc.assign_ik_rig_to_all_ops(SRC, ik_as)
    rc.assign_ik_rig_to_all_ops(TGT, ik_mh)
    rc.auto_map_chains(unreal.AutoMapChainType.EXACT, True)
    rc.auto_align_all_bones(TGT)  # match MetaHuman's A-pose to the Maya rig's bind pose
    mapping = {str(ch.chain_name): str(rc.get_source_chain(ch.chain_name)) for ch in unreal.IKRigController.get_controller(ik_mh).get_retarget_chains()}
    unreal.log("RTG %s mapping: %s" % (name, mapping))
    for a in (ik_mh, ik_as, rtg):
        EAL.save_loaded_asset(a)
    return rtg

def build(name, c):
    maya_mesh = unreal.load_asset(c["maya"] + "/" + c["maya"].rsplit("/", 1)[-1] + "_SKM")
    mh_mesh = unreal.load_asset(c["mh_body"])
    out_dir = "/Game/Animations/Maya/" + name
    clips = [a for a in EAL.list_assets(c["maya"] + "/Anims", recursive=False) if isinstance(unreal.load_asset(a), unreal.AnimSequence)]
    todo = [a for a in clips if REBUILD or not EAL.does_asset_exist("%s/AS_%s_%s" % (out_dir, name, a.rsplit("/", 1)[-1].split(".")[0]))]
    unreal.log("RTG %s: %d imported clips, %d to retarget" % (name, len(clips), len(todo)))
    if not todo:
        return

    rtg_path = "%s/RTG_AS_to_MH_%s" % (RT, name)
    if REBUILD or not EAL.does_asset_exist(rtg_path):
        rtg = setup_retargeter(name, c, maya_mesh, mh_mesh, unreal.load_asset(clips[0]))
    else:
        rtg = unreal.load_asset(rtg_path)  # never edited by hand; rebuilt only with MAYA_REIMPORT=1

    # shortcut: duplicate_and_retarget is deprecated in 5.8 (RunBatchRetarget replaces it); swap when it breaks.
    out = unreal.IKRetargetBatchOperation.duplicate_and_retarget(
        [unreal.EditorAssetLibrary.find_asset_data(a) for a in todo], maya_mesh, mh_mesh, rtg,
        prefix="AS_%s_" % name, target_path=out_dir,
        include_referenced_assets=False, overwrite_existing_files=True)
    for o in out:
        EAL.save_asset(str(o.package_name))
        unreal.log("RTG %s retargeted -> %s" % (name, o.package_name))

for n, cfg in CHARACTERS.items():
    build(n, cfg)
