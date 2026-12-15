"""SEN-111: swap the Mixamo stand-ins for Asmita's Maya batch 2 clips (the _RM copies from ue_trim_clips.py with MAYA_MANIFEST=maya_batch2.json).

Run in the full editor (see local-tooling note): UnrealEditor.exe SoccerGame.uproject -ExecCmds="py <this file>" -unattended -windowed
Logs "SEN111 swap done". Rerun-safe: montages are new assets (AM_*_Maya*), the old stand-in montages stay on disk unused.
Swapped:   flying kick (Cat SH24, Duck SH08), Cat stomp (SH05), Duck head kick (SH10), Cat+Duck+referee argue (SH28/SH39),
           referee card show (Cheetah SH30; SH11 turned the referee away and showed the card for 0.5 s) with the CardShow notify at the raised-hand frame.
Not swapped (no clip per role, see the Linear comment): Duck stomp, Cat head kick, fall / lie / get-up, shove, hug, walk-off, taunt.
"""
import unreal

EAL = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MAYA = "/Game/Animations/Maya"
MONTAGES = "/Game/Characters/Montages"


def save(a):
    assert EAL.save_loaded_asset(a, only_if_is_dirty=False), "save failed " + a.get_path_name()


def montage(name, clip, folder=MONTAGES):
    seq = unreal.load_asset(clip)
    assert seq, "missing " + clip
    path = "%s/%s" % (folder, name)
    if EAL.does_asset_exist(path):
        m = unreal.load_asset(path)
    else:
        f = unreal.AnimMontageFactory()
        f.set_editor_property("source_animation", seq)
        f.set_editor_property("target_skeleton", seq.get_editor_property("skeleton"))
        m = TOOLS.create_asset(name, folder, unreal.AnimMontage, f)
    assert m.get_editor_property("slot_anim_tracks")[0].anim_track.anim_segments[0].anim_reference == seq, path + " plays another clip"
    tracks = m.get_editor_property("slot_anim_tracks")
    t = tracks[0]
    t.set_editor_property("slot_name", "FullBody")
    tracks[0] = t
    m.set_editor_property("slot_anim_tracks", tracks)
    m.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
    m.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
    save(m)
    return m


def kick_notifies(m):
    lib = unreal.AnimationLibrary
    length = m.get_editor_property("sequence_length")
    if "Combat" in [str(n) for n in lib.get_animation_notify_track_names(m)]:
        lib.remove_animation_notify_events_by_track(m, "Combat")
    else:
        lib.add_animation_notify_track(m, "Combat")
    lib.add_animation_notify_event(m, "Combat", length * 0.45, unreal.SoccerImpactNotify)
    state = lib.add_animation_notify_state_event(m, "Combat", 0.0, length * 0.4, unreal.AnimNotifyState_MotionWarping)
    warp = unreal.new_object(unreal.RootMotionModifier_SkewWarp, outer=state)
    warp.set_editor_property("warp_target_name", "AttackTarget")
    state.set_editor_property("root_motion_modifier", warp)
    save(m)


def hand_peak(anim):
    """Time (s) the higher hand is highest: the card is up."""
    mesh = unreal.load_asset("/Game/Cat_Mdl/2N/body_lod0")
    o = unreal.AnimPoseEvaluationOptions()
    o.optional_skeletal_mesh = mesh
    n = int(round(anim.get_play_length() * 25.0))
    best = (-1e9, 0.0)
    for i in range(n + 1):
        t = min(i / 25.0, anim.get_play_length())
        p = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, t, o)
        z = max(unreal.AnimPoseExtensions.get_bone_pose(p, b, unreal.AnimPoseSpaces.WORLD).translation.z for b in ("hand_r", "hand_l"))
        if z > best[0]:
            best = (z, t)
    return best[1]


def set_props(bp_path, props):
    bp = unreal.load_asset(bp_path)
    assert bp, bp_path
    cdo = unreal.get_default_object(bp.generated_class())
    for k, v in props.items():
        cdo.set_editor_property(k, v)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    for k, v in props.items():
        assert cdo.get_editor_property(k) == v, "%s.%s not set" % (bp_path, k)
    save(bp)


def clip(ch, name):
    return "%s/%s/AS_%s_%s_RM" % (MAYA, ch, ch, name)


# (char) -> {property: (montage name, clip)}
PLAN = {
    "Cat": {"flying_kick_montage": ("AM_Cat_FlyingKickMaya", clip("Cat", "FlyingKick_SH24")),
            "stomp_montage": ("AM_Cat_StompMaya", clip("Cat", "Stomp_SH05")),
            "argue_montage": ("AM_Cat_ArgueMaya", clip("Cat", "Argue_SH28"))},
    "Duck": {"flying_kick_montage": ("AM_Duck_FlyingKickMaya", clip("Duck", "FlyingKick_SH08")),
             "head_kick_montage": ("AM_Duck_HeadKickMaya", clip("Duck", "HeadKick_SH10")),
             "argue_montage": ("AM_Duck_ArgueMaya", clip("Duck", "Argue_SH39"))},
}
for ch, plan in PLAN.items():
    props = {}
    for prop, (name, c) in plan.items():
        m = montage(name, c)
        if prop == "flying_kick_montage":
            kick_notifies(m)
        props[prop] = m
    set_props("/Game/Characters/Player/BP_%s_Player" % ch, props)
    unreal.log("SEN111 %s: %s" % (ch, ", ".join("%s=%s" % (k, v.get_name()) for k, v in props.items())))

card = unreal.load_asset(clip("Cheetah", "ShowCard_SH30"))
peak = hand_peak(card)
cm = montage("AM_Referee_ShowCardMayaSH30", card.get_path_name().split(".")[0], "/Game/Characters/Referee")
lib = unreal.AnimationLibrary
lib.remove_animation_notify_events_by_name(cm, "CardShow")
if "Card" not in [str(n) for n in lib.get_animation_notify_track_names(cm)]:
    lib.add_animation_notify_track(cm, "Card")
lib.add_animation_notify_event(cm, "Card", peak, unreal.SoccerCardShowNotify)
save(cm)
ref_args = {"card_montage": cm, "argue_montage": unreal.load_asset("%s/AM_Cat_ArgueMaya" % MONTAGES)}
ref_args["argue_montage"] = montage("AM_Referee_ArgueMaya", clip("Cheetah", "Argue_SH28"), "/Game/Characters/Referee")
set_props("/Game/Characters/Referee/BP_Referee", ref_args)
unreal.log("SEN111 referee card montage %.2fs, CardShow at %.2fs" % (card.get_play_length(), peak))

sm = unreal.load_asset("/Game/Props/Card/SM_Card")
b = sm.get_bounding_box()
unreal.log("SEN111 SM_Card bounds min=%s max=%s slots=%d" % (b.min, b.max, len(sm.get_editor_property("static_materials"))))
unreal.log("SEN111 swap done")
