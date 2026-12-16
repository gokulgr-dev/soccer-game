"""SEN-111: swap the Mixamo stand-ins for Asmita's Maya batch 2 clips (the _RM copies from ue_trim_clips.py with MAYA_MANIFEST=maya_batch2.json).

Run in the full editor (see local-tooling note): UnrealEditor.exe SoccerGame.uproject -ExecCmds="py <this file>" -unattended -windowed
Logs "SEN111 swap done". Rerun-safe: montages are new assets (AM_*_Maya*), the old stand-in montages stay on disk unused.
Swapped:   flying kick (Cat SH24, Duck SH08), Cat stomp (SH05), Duck head kick (SH10), Cat+Duck+referee argue (SH28/SH39),
           referee card show (Cheetah SH30; SH11 turned the referee away and showed the card for 0.5 s) with the CardShow notify at the raised-hand frame.
Not swapped (no clip per role, see the Linear comment): Duck stomp, Cat head kick, fall / lie / get-up, shove, hug, walk-off, taunt.

SEN-168 follow-up (needs the C++ with HitFromKick*/HitFromStomp* built first):
  - The Impact notify and the warp window sit on Maya's contact frame, measured from the clips (not a fraction of the length):
    a flying kick lands where the victim's pelvis starts to move fast (hit_onset); the Duck head kick where the kicking foot swings fastest (foot_contact).
    The Cat stomp has no usable contact (a 3.7 s leap): no notify, the hit lands StompMaxImpactDelay (1 s) after the press.
  - The victim half of each pair is a montage of the same shot: Cat falls from the Duck's SH08 kick, Duck falls from the Cat's SH24 kick, the downed Cat
    reacts to the Duck's SH10 head kick. They start at that contact time (HitFromKickStart / HitFromStompStart).
  - Duck has no stomp clip and Cat no head kick: both properties are cleared and USoccerCombatComponent::TryStomp uses the character's other attack.

SEN-169 (Maya batch 3, built by us from shots already delivered). In SH26 the DUCK stomps and the CAT lies (the batch 2 notes had them backwards).
  - Duck stomp = Duck SH26. Cat stomp (short) = Duck SH26 retargeted to the Cat (replaces the 3.7 s SH05 leap). Impact on the foot landing.
  - Lying Duck reaction = the lying Cat of SH26 retargeted to the Duck (AM_Duck_HitFromStompMaya), started at that landing.
  Also (Tools/maya_batch3.json, ue_maya_batch3_retarget.py): Cat head kick (Duck SH10 -> Cat), Duck + Cat shove (Duck SH36 body check),
  referee shoved back (Cat SH36 fall -> Cheetah).
  Not made: hug (no paired source anywhere in the shots). Walk-off and taunt stay the Mixamo clips (complete, not placeholders).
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


FPS = 25.0  # Maya 'pal'
REST_HEIGHT = {"Cat": 21.0, "Duck": 75.0}  # rest pelvis height: motion is measured in body heights so one threshold fits both
MESH = {"Cat": "/Game/Cat_Mdl/2N/body_lod0", "Duck": "/Game/MetaHumans/Duck_MH/Body/SKM_Duck_MH_BodyMesh"}
POSE, WORLD = unreal.AnimPoseExtensions, unreal.AnimPoseSpaces.WORLD
WARP_LEAD = 0.08  # the warp window ends this long (s) before contact so the body is placed when the foot lands


def bone_track(anim, ch, bone):
    o = unreal.AnimPoseEvaluationOptions()
    o.optional_skeletal_mesh = unreal.load_asset(MESH[ch])
    return [POSE.get_bone_pose(POSE.get_anim_pose_at_time(anim, min(i / FPS, anim.get_play_length()), o), bone, WORLD).translation
            for i in range(int(round(anim.get_play_length() * FPS)) + 1)]


def hit_onset(anim, ch):
    """Time (s) the victim's hit starts: walking back from its fastest pelvis frame while the speed stays over half of that peak."""
    p = bone_track(anim, ch, "pelvis")
    speed = [0.0] + [(p[i] - p[i - 1]).length() * FPS / REST_HEIGHT[ch] for i in range(1, len(p))]
    peak = max(range(len(speed)), key=lambda i: speed[i])
    i = peak
    while i > 1 and speed[i - 1] >= 0.5 * speed[peak]:
        i -= 1
    unreal.log("SEN168 %s hit onset f%d (peak f%d, %.1f H/s)" % (anim.get_name(), i, peak, speed[peak]))
    return i / FPS


def foot_contact(anim, ch, skip=5):
    """Time (s) a foot swings fastest relative to the pelvis (the kick lands), ignoring the first 'skip' frames (retarget settle)."""
    best = (0.0, 0, "")
    pelvis = bone_track(anim, ch, "pelvis")
    for foot in ("ball_l", "ball_r"):
        f = bone_track(anim, ch, foot)
        rel = [f[i] - pelvis[i] for i in range(len(f))]
        for i in range(skip + 1, len(rel)):
            s = (rel[i] - rel[i - 1]).length() * FPS / REST_HEIGHT[ch]
            if s > best[0]:
                best = (s, i, foot)
    unreal.log("SEN168 %s foot contact f%d (%s, %.1f H/s)" % (anim.get_name(), best[1], best[2], best[0]))
    return best[1] / FPS


def stomp_landing(anim, ch):
    """Time (s) a stomping foot lands: the foot with the fastest downward toe speed; the first frame after that peak where its descent has
    slowed to a quarter of it (the plant). Speed-based foot_contact is weak on a stomp, and a clip may start with the foot already in the air."""
    best = (0.0, 0, "")
    for foot in ("ball_l", "ball_r"):
        z = [p.z for p in bone_track(anim, ch, foot)]
        v = [z[i] - z[i - 1] for i in range(1, len(z))]
        k = min(range(len(v)), key=lambda i: v[i])
        if -v[k] > best[0]:
            best = (-v[k], next(i for i in range(k, len(v)) if v[i] >= 0.25 * v[k]) + 1, foot)
    unreal.log("SEN169 %s stomp landing f%d (%s, peak descent %.1f cm/frame)" % (anim.get_name(), best[1], best[2], best[0]))
    return best[1] / FPS


def impact_notify(m, contact, warp=False):
    """SoccerImpactNotify at 'contact' (s); with warp=True also the Motion Warping window over the lunge, ending WARP_LEAD before it."""
    lib = unreal.AnimationLibrary
    if "Combat" in [str(n) for n in lib.get_animation_notify_track_names(m)]:
        lib.remove_animation_notify_events_by_track(m, "Combat")
    else:
        lib.add_animation_notify_track(m, "Combat")
    lib.add_animation_notify_event(m, "Combat", contact, unreal.SoccerImpactNotify)
    if warp:
        state = lib.add_animation_notify_state_event(m, "Combat", 0.0, max(contact - WARP_LEAD, 0.04), unreal.AnimNotifyState_MotionWarping)
        w = unreal.new_object(unreal.RootMotionModifier_SkewWarp, outer=state)
        w.set_editor_property("warp_target_name", "AttackTarget")
        state.set_editor_property("root_motion_modifier", w)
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
        got = cdo.get_editor_property(k)
        assert (abs(got - v) < 1e-4 if isinstance(v, float) else got == v), "%s.%s not set (%s)" % (bp_path, k, got)
    save(bp)


def clip(ch, name):
    return "%s/%s/AS_%s_%s_RM" % (MAYA, ch, ch, name)


# (char) -> {property: (montage name, clip)}
PLAN = {
    "Cat": {"flying_kick_montage": ("AM_Cat_FlyingKickMaya", clip("Cat", "FlyingKick_SH24")),
            # SEN-169: SH26 is the DUCK stomping a lying Cat (1.4 s, from standing). Retargeted to the Cat it replaces the 3.7 s SH05 leap.
            "stomp_montage": ("AM_Cat_StompShortMaya", clip("Cat", "StompFromDuck_SH26")),
            "argue_montage": ("AM_Cat_ArgueMaya", clip("Cat", "Argue_SH28")),
            # SEN-169: built by us (Tools/ue_maya_batch3_retarget.py), not delivered by Maya
            "head_kick_montage": ("AM_Cat_HeadKickMaya", clip("Cat", "HeadKickFromDuck_SH10")),
            "shove_montage": ("AM_Cat_ShoveMaya", clip("Cat", "Shove_SH36"))},
    "Duck": {"flying_kick_montage": ("AM_Duck_FlyingKickMaya", clip("Duck", "FlyingKick_SH08")),
             "head_kick_montage": ("AM_Duck_HeadKickMaya", clip("Duck", "HeadKick_SH10")),
             "argue_montage": ("AM_Duck_ArgueMaya", clip("Duck", "Argue_SH39")),
             "stomp_montage": ("AM_Duck_StompMaya", clip("Duck", "Stomp_SH26")),
             "shove_montage": ("AM_Duck_ShoveMaya", clip("Duck", "Shove_SH36"))},
}
# The victim of each attack is the other character's clip of the same shot (SEN-168): Cat falls from the Duck's SH08 kick, the Duck from the
# Cat's SH24 kick, and the downed Cat reacts to the Duck's SH10 head kick.
VICTIM = {"Cat": ("HitFromKick", "FlyingKick_SH08"), "Duck": ("HitFromKick", "FlyingKick_SH24")}
CAT_DOWNED = ("HitFromStomp", "HeadKick_SH10")


def load(path):
    a = unreal.load_asset(path)
    assert a, "missing " + path
    return a


def shot_space(ch, name):
    """The trimmed clip before the root-motion copy: it keeps the knock-back travel that the hit onset is measured on."""
    return load("%s/%s/AS_%s_%s" % (MAYA, ch, ch, name))


kick_contact = {  # attacker -> when its kick lands (s): where the paired victim's pelvis starts to move fast
    "Duck": hit_onset(shot_space("Cat", "FlyingKick_SH08"), "Cat"),
    "Cat": hit_onset(shot_space("Duck", "FlyingKick_SH24"), "Duck"),
}
# The Impact notify sits on the foot contact frame. USoccerCombatComponent::StompMaxImpactDelay stays as the cap.
# Duck head kick (SH10): fastest foot swing. Stomps (Duck SH26, and the Cat's retargeted copy; SEN-169): where the raised foot lands.
# The lying Duck's reaction (the lying Cat of SH26, retargeted) starts at that same landing time: same shot, same timeline.
stomp_contact = {"Duck": foot_contact(load(clip("Duck", "HeadKick_SH10")), "Duck")}
SH26_LANDING = stomp_landing(load(clip("Duck", "Stomp_SH26")), "Duck")

def attack_contact(prop, ch, c):
    """Impact time (s) of a stomp / head kick montage: the two original clips are measured once above, the SEN-169 ones from their own clip."""
    if (ch, prop) == ("Duck", "head_kick_montage"):
        return stomp_contact[ch]
    if prop == "stomp_montage":
        return stomp_landing(load(c), ch)
    return foot_contact(load(c), ch)


for ch, plan in PLAN.items():
    props = {}
    for prop, (name, c) in plan.items():
        m = montage(name, c)
        if prop == "flying_kick_montage":
            impact_notify(m, kick_contact[ch], warp=True)
        elif prop in ("head_kick_montage", "stomp_montage"):
            impact_notify(m, attack_contact(prop, ch, c))  # replaces any Impact an earlier run put there
        props[prop] = m
    kind, shot_clip = VICTIM[ch]
    props["hit_from_kick_montage"] = montage("AM_%s_%sMaya" % (ch, kind), clip(ch, shot_clip))
    props["hit_from_kick_start"] = kick_contact["Duck" if ch == "Cat" else "Cat"]  # the attacker's contact time = the victim's start
    if ch == "Cat":  # the downed Cat reacts to the Duck's head kick, from where that kick lands
        props["hit_from_stomp_montage"] = montage("AM_Cat_HitFromStompMaya", clip("Cat", CAT_DOWNED[1]))
        props["hit_from_stomp_start"] = stomp_contact["Duck"]
    else:  # the lying Duck reacts to a stomp (SEN-169): the lying Cat of SH26 retargeted, from where the Duck's stomp lands
        props["hit_from_stomp_montage"] = montage("AM_Duck_HitFromStompMaya", clip("Duck", "LyingHit_SH26"))
        props["hit_from_stomp_start"] = SH26_LANDING
    set_props("/Game/Characters/Player/BP_%s_Player" % ch, props)
    unreal.log("SEN111 %s: %s" % (ch, ", ".join("%s=%s" % (k, getattr(v, "get_name", lambda: v)()) for k, v in props.items())))

# SEN-169: the referee's shoved-back fall is the Cat's SH36 fall retargeted onto the Cheetah (BP_Referee is on the Cheetah skeleton).
shoved = montage("Cheetah_AM_Referee_ShovedBackMayaSH36", "%s/Cheetah/AS_Cheetah_ShovedBack_SH36_RM" % MAYA, "/Game/Characters/Referee/Cheetah")
set_props("/Game/Characters/Referee/BP_Referee", {"shoved_back_montage": shoved})
unreal.log("SEN169 referee shoved_back_montage=%s (%.2fs)" % (shoved.get_name(), shoved.get_play_length()))

# The referee is the Cheetah now (Tools/ue_cheetah_*.py builds BP_Referee on its own skeleton). This MetaHuman-skeleton argue
# montage stays only as the source ue_cheetah_referee.py retargets; the card show is built there from SH29 + SH30.
montage("AM_Referee_ArgueMaya", clip("Cheetah", "Argue_SH28"), "/Game/Characters/Referee")

sm = unreal.load_asset("/Game/Props/Card/SM_Card")
b = sm.get_bounding_box()
unreal.log("SEN111 SM_Card bounds min=%s max=%s slots=%d" % (b.min, b.max, len(sm.get_editor_property("static_materials"))))
unreal.log("SEN111 swap done")
