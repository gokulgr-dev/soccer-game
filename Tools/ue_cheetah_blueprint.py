"""Cheetah referee, step 3: stand-in materials, locomotion speeds and a new BP_Referee built on Cheetah_SKM.

Run headless, editor closed, after ue_cheetah_mesh.py and ue_cheetah_referee.py:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_cheetah_blueprint.py
BP_Referee must not exist yet (the old one was a Cat player copy): delete Content/Characters/Referee/BP_Referee.uasset first.

  Materials  M_Referee_Flat + four MI_Cheetah_* in /Game/Characters/Referee/Cheetah/Materials, put on the mesh's four slots.
             PLACEHOLDER: David's Cheetah textures were never delivered (the Maya files point at his D: drive), see SEN-119 part 1.
  Speeds     The retargeted locomotion clips play in place, and a Cheetah's stride is ~2.6x the Cat's. The blend space's
             Speed axis becomes the Cat's values times k, k = Cheetah / Cat stance-foot speed on Jog and Sprint (the
             method is first checked against the Cat's root-travel speeds). AnimSpeedScale is the formula
             ue_anim_bp_setup.py uses, against the Duck's speeds: both teams and the referee move at the Duck's pace.
  Blueprint  BP_Referee, parent ASoccerReferee. Inherited mesh = Cheetah_SKM at x0.5 (368 -> 184 cm, a player's height),
             Cheetah_ABP_SoccerPlayer, the retargeted blend space and montages, card prop on Wrist_R.
Logs "CHEETAH blueprint done". Rerun-safe except for BP_Referee (delete it first, as above).
"""
import math

import unreal

EAL = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
POSE, WORLD = unreal.AnimPoseExtensions, unreal.AnimPoseSpaces.WORLD
SUBOBJ = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
SDL = unreal.SubobjectDataBlueprintFunctionLibrary

REF_DIR = "/Game/Characters/Referee"
CH = REF_DIR + "/Cheetah"
MESH_PATH = "/Game/Imported/Maya/Cheetah/Cheetah_SKM"
MESH_SCALE = 0.5            # Cheetah_SKM is 368 cm tall in rig units; players are ~180 cm
CAPSULE_HALF_HEIGHT = 90.0  # ASoccerCharacter's capsule
CARD_LENGTH_CM = 25.0       # the card's long edge in the world (it is a big, readable prop, not a real 12 cm card)
ARCADE_SPRINT_SPEED = 600.0  # keep equal to ASoccerCharacter::SprintSpeed, as in ue_anim_bp_setup.py
MOVING = ["Jog", "Sprint", "StrafeL", "StrafeR", "JogBack", "JogDiag", "JogDiag2", "JogBackDiag", "JogBackDiag2"]

# Slot name -> (linear colour, roughness). Stand-ins until the real textures exist: tan fur, black kit.
LOOK = {
    "Body_MT": ((0.60, 0.30, 0.05), 0.85),
    "Decorations_MT": ((0.025, 0.025, 0.03), 0.7),
    "Other_MT": ((0.06, 0.06, 0.07), 0.6),
    "Eye_MT": ((0.85, 0.75, 0.35), 0.2),
}


def save(a):
    assert EAL.save_loaded_asset(a, only_if_is_dirty=False), "save failed " + a.get_path_name()


# ---- materials -----------------------------------------------------------------------------------------------------
def materials(mesh):
    mdir = CH + "/Materials"
    parent_path = mdir + "/M_Referee_Flat"
    parent = unreal.load_asset(parent_path) if EAL.does_asset_exist(parent_path) else None
    if parent is None:
        parent = TOOLS.create_asset("M_Referee_Flat", mdir, unreal.Material, unreal.MaterialFactoryNew())
        color = MEL.create_material_expression(parent, unreal.MaterialExpressionVectorParameter, -400, 0)
        color.set_editor_property("parameter_name", "Color")
        color.set_editor_property("default_value", unreal.LinearColor(0.5, 0.5, 0.5, 1))
        MEL.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
        rough = MEL.create_material_expression(parent, unreal.MaterialExpressionScalarParameter, -400, 200)
        rough.set_editor_property("parameter_name", "Roughness")
        rough.set_editor_property("default_value", 0.7)
        MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
        parent.set_editor_property("used_with_skeletal_mesh", True)
        MEL.layout_material_expressions(parent)
        MEL.recompile_material(parent)
        save(parent)
    slots = mesh.get_editor_property("materials")
    for i, slot in enumerate(slots):
        name = str(slot.material_slot_name)
        assert name in LOOK, "no stand-in look for slot " + name
        rgb, rough = LOOK[name]
        mi_path = "%s/MI_Cheetah_%s" % (mdir, name.replace("_MT", ""))
        mi = unreal.load_asset(mi_path) if EAL.does_asset_exist(mi_path) else TOOLS.create_asset(
            mi_path.rsplit("/", 1)[1], mdir, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        MEL.set_material_instance_parent(mi, parent)
        MEL.set_material_instance_vector_parameter_value(mi, "Color", unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1))
        MEL.set_material_instance_scalar_parameter_value(mi, "Roughness", rough)
        save(mi)
        slot.set_editor_property("material_interface", mi)
        slots[i] = slot  # array items are copies: write them back
    mesh.set_editor_property("materials", slots)
    save(mesh)
    unreal.log("CHEETAH materials: %s" % [(str(s.material_slot_name), s.material_interface.get_name()) for s in mesh.get_editor_property("materials")])


# ---- locomotion speeds ---------------------------------------------------------------------------------------------
def stance_speed(anim, mesh, world_scale, feet=("Ankle_L", "Ankle_R"), pelvis="Root_M"):
    """Average speed (cm/s, world) of the stance foot relative to the pelvis over one loop: the ground speed the clip
    is animated for. Stance = the frames where that ankle is in the lowest 15% of its height range."""
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    length = anim.get_play_length()
    n = max(unreal.AnimationLibrary.get_num_frames(anim), 24)
    dt = length / n
    pos = {f: [] for f in feet}
    for i in range(n):
        pose = POSE.get_anim_pose_at_time(anim, i * dt, opts)
        pel = POSE.get_bone_pose(pose, pelvis, WORLD).translation
        for f in feet:
            p = POSE.get_bone_pose(pose, f, WORLD).translation
            pos[f].append((p.x - pel.x, p.y - pel.y, p.z))
    speeds = []
    for f in feet:
        zs = [p[2] for p in pos[f]]
        lo, hi = min(zs), max(zs)
        low = lo + 0.15 * (hi - lo)
        for i in range(n):
            j = (i + 1) % n
            if zs[i] <= low and zs[j] <= low:
                speeds.append(math.hypot(pos[f][j][0] - pos[f][i][0], pos[f][j][1] - pos[f][i][1]) / dt)
    assert speeds, "no stance frames in " + anim.get_name()
    return sum(speeds) / len(speeds) * world_scale




def clip_speed_in_bs(bs, clip_name):
    for s in bs.get_editor_property("sample_data"):
        if s.get_editor_property("animation").get_name() == clip_name:
            return s.get_editor_property("sample_value").y
    raise KeyError(clip_name)


def locomotion(mesh):
    """Rewrite the retargeted blend space's Speed axis for the Cheetah's stride; returns (blend space, AnimSpeedScale).

    The retargeted clips play in place, so there is no root travel to read. The Cat's blend space already has every
    clip's speed (measured from root travel, x2.2 mesh scale). Retargeting scales every clip's stride by the same
    factor, so each Speed value is the Cat's times k, where k = (Cheetah stance-foot speed) / (Cat stance-foot speed)
    on Jog and Sprint. Both sides use the same stance-foot method, so its bias cancels. The method is first checked on
    the Cat's Jog against its root travel.
    """
    cat_mesh = unreal.load_asset("/Game/Cat_Mdl/2N/body_lod0")
    cat_scale = 2.2  # BP_Cat_MH1's Root, see cat-duck-proportions
    cat_bs = unreal.load_asset("/Game/Characters/Locomotion/BS_Cat_Locomotion")
    cat_jog = unreal.load_asset("/Game/Animations/Mixamo/Locomotion/AS_Cat_Jog")
    by_stance = stance_speed(cat_jog, cat_mesh, cat_scale, ("foot_l", "foot_r"), "pelvis")
    by_root = clip_speed_in_bs(cat_bs, "AS_Cat_Jog")
    unreal.log("CHEETAH validate: Cat Jog stance-foot %.0f vs root travel %.0f cm/s (world)" % (by_stance, by_root))
    assert abs(by_stance - by_root) < 0.25 * by_root, "stance-foot measure disagrees with root travel: do not trust it"

    ratios = []
    for clip in ("Jog", "Sprint"):
        cat = stance_speed(unreal.load_asset("/Game/Animations/Mixamo/Locomotion/AS_Cat_" + clip), cat_mesh, cat_scale, ("foot_l", "foot_r"), "pelvis")
        chee = stance_speed(unreal.load_asset("%s/Cheetah_AS_Cat_%s" % (CH, clip)), mesh, MESH_SCALE)
        ratios.append(chee / cat)
        unreal.log("CHEETAH %s stance-foot: Cat %.0f, Cheetah %.0f cm/s -> x%.2f" % (clip, cat, chee, chee / cat))
    assert abs(ratios[0] - ratios[1]) < 0.25 * ratios[0], "Jog and Sprint disagree on the Cheetah/Cat stride ratio: %s" % ratios
    k = sum(ratios) / len(ratios)

    bs = unreal.load_asset(CH + "/Cheetah_BS_Cat_Locomotion")
    measured = {}
    for clip in MOVING:
        if unreal.load_asset("%s/Cheetah_AS_Cat_%s" % (CH, clip)) is None:
            continue
        measured[clip] = clip_speed_in_bs(cat_bs, "AS_Cat_" + clip) * k
        unreal.log("CHEETAH %-12s %6.0f cm/s (Cat %.0f x %.2f)" % (clip, measured[clip], clip_speed_in_bs(cat_bs, "AS_Cat_" + clip), k))
    samples = list(bs.get_editor_property("sample_data"))
    for i, s in enumerate(samples):
        name = s.get_editor_property("animation").get_name().replace("Cheetah_AS_Cat_", "")
        if name in measured:
            v = s.get_editor_property("sample_value")
            s.set_editor_property("sample_value", unreal.Vector(v.x, measured[name], 0.0))
            samples[i] = s
    bs.set_editor_property("sample_data", samples)
    params = list(bs.get_editor_property("blend_parameters"))
    p = params[1]
    p.set_editor_property("max", math.ceil(max(measured.values()) / 50.0) * 50.0)
    params[1] = p
    bs.set_editor_property("blend_parameters", params)
    save(bs)

    duck = unreal.load_asset("/Game/Characters/Locomotion/BS_Duck_Locomotion")
    ref = {c: clip_speed_in_bs(duck, "AS_Duck_" + c) for c in ("Jog", "Sprint")}
    scale = (ref["Jog"] / measured["Jog"] + ref["Sprint"] / measured["Sprint"]) / 2.0
    scale *= ARCADE_SPRINT_SPEED / ref["Sprint"]
    unreal.log("CHEETAH AnimSpeedScale %.2f (Duck Jog %.0f Sprint %.0f, Cheetah Jog %.0f Sprint %.0f)" % (
        scale, ref["Jog"], ref["Sprint"], measured["Jog"], measured["Sprint"]))
    return bs, scale


# ---- card show -----------------------------------------------------------------------------------------------------
FPS = 25.0            # the Maya clips are baked per frame at 25 fps (ue_trim_clips.py)
CARD_HOLD_S = 1.0     # the raised card is held this long between the raise and the lowering
CARD_LOWER_S = 1.1    # how much of SH30 (the lowering) is played: up to where the arm is nearly down


def read_local(anim, mesh, bones, i0, i1):
    """Local (translation, rotation, scale) per bone for frames i0..i1 inclusive."""
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    keys = {b: [] for b in bones}
    for i in range(i0, i1 + 1):
        pose = POSE.get_anim_pose_at_time(anim, min(i / FPS, anim.get_play_length()), opts)
        for b in bones:
            t = POSE.get_bone_pose(pose, b, unreal.AnimPoseSpaces.LOCAL)
            keys[b].append((t.translation, t.rotation, t.scale3d))
    return keys


def wrist_over_head(anim, mesh):
    """First time (s) the right wrist is above the head: the card is up."""
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    n = int(round(anim.get_play_length() * FPS))
    for i in range(n + 1):
        pose = POSE.get_anim_pose_at_time(anim, min(i / FPS, anim.get_play_length()), opts)
        if POSE.get_bone_pose(pose, "Wrist_R", WORLD).translation.z > POSE.get_bone_pose(pose, "Head_M", WORLD).translation.z:
            return i / FPS
    raise AssertionError("the wrist never passes the head in " + anim.get_name())


CARD_FACE_YAW = 90.0  # deg about the vertical: the referee stands beside the offender, so the card-cut camera sees him in profile


def card_grip(mesh, clip, t):
    """(CardOffset, CardRotation) in Wrist_R's space that stand SM_Card upright in the raised hand, broad face toward the card-cut camera.

    SM_Card's pivot is the grip, its length runs along local +Z, its width along X, its thin side along Y. The wanted rotation in
    rig component space is Rd = yaw CARD_FACE_YAW about Z: long axis up, width along the rig's forward (+Y), broad face to the
    referee's side, which is what the camera cut (placed square to the line referee -> offender) looks at. The card's rotation in
    the wrist's frame is then conj(wrist) applied after Rd, taken axis by axis. The offset moves the grip from the wrist joint to
    the middle of the palm along the hand (wrist X points to the fingers).
    """
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    pose = POSE.get_anim_pose_at_time(clip, t, opts)
    wrist = POSE.get_bone_pose(pose, "Wrist_R", WORLD)
    mid = POSE.get_bone_pose(pose, "MiddleFinger1_R", WORLD).translation
    palm = (mid - wrist.translation).length() * 0.6
    q = wrist.rotation
    inverse = unreal.Quat(-q.x, -q.y, -q.z, q.w)  # a unit quaternion's inverse is its conjugate
    wanted = unreal.Rotator(roll=0.0, pitch=0.0, yaw=CARD_FACE_YAW).quaternion()
    z = inverse.rotate_vector(wanted.rotate_vector(unreal.Vector(0, 0, 1)))
    x = inverse.rotate_vector(wanted.rotate_vector(unreal.Vector(1, 0, 0)))
    rotation = unreal.MathLibrary.make_rot_from_zx(z, x)
    for local in (unreal.Vector(1, 0, 0), unreal.Vector(0, 1, 0), unreal.Vector(0, 0, 1)):
        got = wrist.rotation.rotate_vector(rotation.quaternion().rotate_vector(local))  # the card's axis in component space
        want = wanted.rotate_vector(local)
        assert (got - want).length() < 0.01, "card axis %s ends up at %s, not %s" % (local, got, want)
    unreal.log("CHEETAH card grip: offset X=%.1f rig units, rotation %s" % (palm, rotation))
    return unreal.Vector(palm, 0.0, 0.0), rotation


def card_montage(mesh):
    """AM_Cheetah_ShowCard: SH29 (raise) + a hold on its last frame + the first CARD_LOWER_S of SH30 (lower), with the
    CardShow notify where the wrist passes the head. SH30 alone starts with the arm up and lowers it at once, so the
    card appeared as the arm came down."""
    raise_clip = unreal.load_asset(CH + "/Cheetah_AS_Cheetah_ShowCard_SH29_RM")
    lower_clip = unreal.load_asset(CH + "/Cheetah_AS_Cheetah_ShowCard_SH30_RM")
    n_raise = int(round(raise_clip.get_play_length() * FPS))
    n_lower = int(round(CARD_LOWER_S * FPS))
    n_hold = int(round(CARD_HOLD_S * FPS))
    assert abs(unreal.AnimationLibrary.get_num_frames(raise_clip) / raise_clip.get_play_length() - FPS) < 0.05, "SH29 is not 25 fps"
    bones = [str(b) for b in unreal.AnimationLibrary.get_animation_track_names(raise_clip)]
    a = read_local(raise_clip, mesh, bones, 0, n_raise)
    b = read_local(lower_clip, mesh, bones, 1, n_lower)  # frame 0 is the pose SH29 ends in
    keys = {bone: a[bone] + [a[bone][-1]] * n_hold + b[bone] for bone in bones}
    total = len(keys[bones[0]])

    name = "Cheetah_AS_ShowCard_Raise_Hold_Lower"
    path = "%s/%s" % (CH, name)
    clip = unreal.load_asset(path) if EAL.does_asset_exist(path) else TOOLS.duplicate_asset(name, CH, raise_clip)
    ctl = clip.controller
    ctl.open_bracket("Cheetah card show")
    ctl.set_number_of_frames(unreal.FrameNumber(total - 1))
    for bone, k in keys.items():
        ctl.set_bone_track_keys(bone, [x[0] for x in k], [x[1] for x in k], [x[2] for x in k])
    ctl.close_bracket()
    assert abs(clip.get_play_length() - (total - 1) / FPS) < 1e-3, (clip.get_play_length(), total)
    save(clip)

    mpath = CH + "/Cheetah_AM_ShowCard"
    if EAL.does_asset_exist(mpath):
        m = unreal.load_asset(mpath)  # reused on rerun (a montage can't be re-created in the session that deleted it)
    else:
        f = unreal.AnimMontageFactory()
        f.set_editor_property("source_animation", clip)
        f.set_editor_property("target_skeleton", clip.get_editor_property("skeleton"))
        m = TOOLS.create_asset("Cheetah_AM_ShowCard", CH, unreal.AnimMontage, f)
    assert m.get_editor_property("slot_anim_tracks")[0].anim_track.anim_segments[0].anim_reference == clip
    assert abs(m.get_play_length() - clip.get_play_length()) < 1e-3, "the clip changed length: delete Cheetah_AM_ShowCard.uasset (editor closed) and rerun"
    tracks = m.get_editor_property("slot_anim_tracks")
    t = tracks[0]
    t.set_editor_property("slot_name", "FullBody")
    tracks[0] = t
    m.set_editor_property("slot_anim_tracks", tracks)
    m.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
    m.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
    lib = unreal.AnimationLibrary
    if "Card" not in [str(x) for x in lib.get_animation_notify_track_names(m)]:
        lib.add_animation_notify_track(m, "Card")
    lib.remove_animation_notify_events_by_name(m, "CardShow")
    up = wrist_over_head(raise_clip, mesh)
    lib.add_animation_notify_event(m, "Card", up, unreal.SoccerCardShowNotify)
    save(m)
    unreal.log("CHEETAH card montage %.2fs (raise %.2fs + hold %.2fs + lower %.2fs), CardShow at %.2fs" % (
        m.get_play_length(), raise_clip.get_play_length(), CARD_HOLD_S, CARD_LOWER_S, up))
    return m


# ---- blueprint -----------------------------------------------------------------------------------------------------
def template(bp, name):
    for h in SUBOBJ.k2_gather_subobject_data_for_blueprint(bp):
        d = SUBOBJ.k2_find_subobject_data_from_handle(h)
        if SDL.is_component(d) and str(SDL.get_variable_name(d)) == name:
            return SDL.get_object(d)
    raise RuntimeError("%s has no component %s; it has %s" % (bp.get_name(), name, [str(SDL.get_variable_name(SUBOBJ.k2_find_subobject_data_from_handle(h))) for h in SUBOBJ.k2_gather_subobject_data_for_blueprint(bp)]))


def card_scale():
    """CardScale for a CARD_LENGTH_CM long edge: the prop inherits the body's x0.5."""
    box = unreal.load_asset("/Game/Props/Card/SM_Card").get_bounding_box()
    longest = max(box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z)
    return CARD_LENGTH_CM / (longest * MESH_SCALE)


def blueprint(mesh, bs, speed_scale):
    path = REF_DIR + "/BP_Referee"
    assert not EAL.does_asset_exist(path), "delete the old BP_Referee (Cat player copy) first: " + path
    f = unreal.BlueprintFactory()
    f.set_editor_property("parent_class", unreal.SoccerReferee)
    bp = TOOLS.create_asset("BP_Referee", REF_DIR, unreal.Blueprint, f)
    assert bp, "could not create " + path
    abp = unreal.load_asset(CH + "/Cheetah_ABP_SoccerPlayer")

    body = template(bp, "Mesh")  # ACharacter's inherited mesh (its object name is CharacterMesh0, its variable name Mesh)
    body.set_editor_property("skeletal_mesh_asset", mesh)
    body.set_editor_property("animation_mode", unreal.AnimationMode.ANIMATION_BLUEPRINT)
    body.set_editor_property("anim_class", abp.generated_class())
    body.set_editor_property("relative_location", unreal.Vector(0.0, 0.0, -CAPSULE_HALF_HEIGHT))
    body.set_editor_property("relative_rotation", unreal.Rotator(roll=0.0, pitch=0.0, yaw=-90.0))  # the rig faces +Y
    body.set_editor_property("relative_scale3d", unreal.Vector(MESH_SCALE, MESH_SCALE, MESH_SCALE))
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)

    montages = {
        "card_montage": card_montage(mesh),
        "argue_montage": unreal.load_asset(CH + "/Cheetah_AM_Referee_ArgueMaya"),
        "shoved_back_montage": unreal.load_asset(CH + "/Cheetah_AM_Referee_ShovedBackMayaSH36") or unreal.load_asset(CH + "/Cheetah_AM_Cat_ShovedBack"),  # SEN-169: the Maya SH36 fall, built by ue_maya_batch2_swap.py
    }
    cdo = unreal.get_default_object(bp.generated_class())
    grip_offset, grip_rotation = card_grip(mesh, unreal.load_asset(CH + "/Cheetah_AS_ShowCard_Raise_Hold_Lower"),
                                           unreal.load_asset(CH + "/Cheetah_AS_Cheetah_ShowCard_SH29_RM").get_play_length() + CARD_HOLD_S / 2)
    props = dict(montages, locomotion_blend_space=bs, anim_speed_scale=speed_scale, card_bone="Wrist_R", card_scale=card_scale(),
                 card_offset=grip_offset, card_rotation=grip_rotation)
    for k, v in props.items():
        cdo.set_editor_property(k, v)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    for k, v in props.items():
        got = cdo.get_editor_property(k)
        if isinstance(v, (unreal.Vector, unreal.Rotator)):  # structs: no exact float compare
            continue
        assert (abs(got - v) < 1e-4 if isinstance(v, float) else got == v), "%s.%s not set (%s)" % (path, k, got)
    assert cdo.get_editor_property("is_referee") is True
    save(bp)
    unreal.log("CHEETAH %s ready: AnimSpeedScale %.2f, CardScale %.2f" % (path, speed_scale, props["card_scale"]))


mesh = unreal.load_asset(MESH_PATH)
assert mesh and mesh.get_bounds().box_extent.z > 100, "run ue_cheetah_mesh.py first"
materials(mesh)
bs, speed_scale = locomotion(mesh)
blueprint(mesh, bs, speed_scale)
unreal.log("CHEETAH blueprint done")
