"""The keeper's catch, scoop and throw montages and his set stance, from the Mixamo goalkeeper clips, set on both player Blueprints.

Each save montage (the two dives of ue_keeper_dive_setup.py too) gets a KickContact notify at the frame the hands are where the ball is:
ASoccerAIController::StartSave times the clip so that this frame and the ball come together. On the throw it is where the ball leaves the hand.
Editor closed, C++ built first; safe to rerun:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=<repo>/Tools/ue_keeper_setup.py -unattended -nullrhi
Logs "KEEPER done".
"""
import os
import re
import stat

import unreal

EAL, LIB = unreal.EditorAssetLibrary, unreal.AnimationLibrary
POSE, WORLD = unreal.AnimPoseExtensions, unreal.AnimPoseSpaces.WORLD
MONTAGES, CLIPS = "/Game/Characters/Montages", "/Game/Animations/Mixamo/Goalkeeper"
MESH = {"Cat": ("/Game/Cat_Mdl/2N/body_lod0", 2.2), "Duck": ("/Game/MetaHumans/Duck_MH/Body/SKM_Duck_MH_BodyMesh", 1.0)}
# property on ASoccerCharacter: (montage suffix, clip suffix, how the contact frame is found)
MOVES = {
    "dive_left_montage": ("GK_DiveLeftHigh", "GK_DiveSave2_Mirror", "stretch"),  # not GK_DiveSave: his hands stay at his knees, the ball goes over his back
    "dive_right_montage": ("GK_DiveRight", "GK_DiveSave2", "stretch"),
    "catch_montage": ("GK_ChestCatch", "GK_Catch2", "high"),  # not GK_Catch: that one folds forward onto the ball
    "high_catch_montage": ("GK_HighCatch", "GK_Catch4", "high"),
    "scoop_montage": ("GK_Scoop", "GK_Scoop", "low"),
    "throw_montage": ("GK_Throw", "GK_Throw", "fast"),
}
MIRROR = "GK_DiveSave2"  # made into <name>_Mirror
READY = "/Game/Animations/Mixamo/Ball/AS_%s_GK_Idle"
STEP = 1.0 / 30.0


def log(msg):
    unreal.log("KEEPER " + msg)


def make_writable(path):
    f = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), path[len("/Game/"):] + ".uasset")
    if os.path.exists(f):
        os.chmod(f, os.stat(f).st_mode | stat.S_IWRITE)


def save(asset):
    path = asset.get_path_name().split(".")[0]
    make_writable(path)
    assert EAL.save_loaded_asset(asset, only_if_is_dirty=False), "save failed " + path


def montage(name, clip):
    path = "%s/%s" % (MONTAGES, name)
    seq = unreal.load_asset(clip)
    assert seq, "missing clip " + clip
    if EAL.does_asset_exist(path):
        m = unreal.load_asset(path)
    else:
        f = unreal.AnimMontageFactory()
        f.set_editor_property("source_animation", seq)
        f.set_editor_property("target_skeleton", seq.get_editor_property("skeleton"))
        m = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, MONTAGES, unreal.AnimMontage, f)
    tracks = m.get_editor_property("slot_anim_tracks")
    track = tracks[0]  # array items are copies: edit, then write the item and the array back
    assert track.anim_track.anim_segments[0].anim_reference == seq, "%s plays another clip: delete it (editor closed) and rerun" % path
    track.set_editor_property("slot_name", "FullBody")
    tracks[0] = track
    m.set_editor_property("slot_anim_tracks", tracks)
    m.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
    m.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
    return m, seq


def mirrored(source, mesh):
    """The same clip to the other side. Each bone gets what its partner does away from the rest pose, as seen in a mirror."""
    name = source.get_name() + "_Mirror"
    path = "%s/%s" % (CLIPS, name)
    clip = unreal.load_asset(path) if EAL.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().duplicate_asset(name, CLIPS, source)
    frames, length = LIB.get_num_frames(source), source.get_play_length()
    raw_opts, opts = unreal.AnimPoseEvaluationOptions(), unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    raw_opts.set_editor_property("should_retarget", False)  # the keys as they are stored
    flip = lambda q: unreal.Quat(q.x, -q.y, -q.z, q.w)  # he looks along Y, so his sides are X
    bones = [str(b) for b in LIB.get_animation_track_names(source)]
    swap = {"l": "r", "r": "l"}
    other = {b: re.sub(r"_([lr])(?=_|$)", lambda m: "_" + swap[m.group(1)], b) for b in bones}
    other = {b: o if o in bones else b for b, o in other.items()}
    parent = {b: str(LIB.find_bone_path_to_root(source, b)[1]) for b in bones if b != "root"}
    keys = {b: ([], []) for b in bones}
    for i in range(frames + 1):
        time = min(length, i * length / frames)
        raw, posed = POSE.get_anim_pose_at_time(source, time, raw_opts), POSE.get_anim_pose_at_time(source, time, opts)
        turn = {}

        def world(b):
            if b not in turn:
                o = other.get(b, b)
                away = POSE.get_bone_pose(posed, o, WORLD).rotation * POSE.get_ref_bone_pose(posed, o, WORLD).rotation.inversed()
                turn[b] = flip(away) * POSE.get_ref_bone_pose(posed, b, WORLD).rotation
            return turn[b]

        root, hips = (POSE.get_bone_pose(raw, b, WORLD).translation for b in ("root", "pelvis"))
        for b in bones:
            if b == "root":
                place, q = unreal.Vector(-root.x, root.y, root.z), world(b)
            else:
                up = world(parent[b]).inversed()
                q = up * world(b)
                place = up.rotate_vector(unreal.Vector(root.x - hips.x, hips.y - root.y, hips.z - root.z)) if b == "pelvis" else POSE.get_bone_pose(raw, b, unreal.AnimPoseSpaces.LOCAL).translation
            keys[b][0].append(place)
            keys[b][1].append(q.normalized())
    control = clip.controller
    control.open_bracket("mirror")
    for b, (places, turns) in keys.items():
        assert control.set_bone_track_keys(b, places, turns, [unreal.Vector(1, 1, 1)] * len(places)), b
    control.close_bracket()
    off = max(dist((p[0], -p[1], p[2]), q) for a, b in zip(path_of(source, mesh, 1.0), path_of(clip, mesh, 1.0)) for p, q in ((a[1], b[2]), (a[2], b[1]), (a[3], b[3])))
    log("%s: hands and hips %.1f cm at most from the mirror image" % (name, off))
    assert off < 3.0, name
    save(clip)


def path_of(seq, mesh, scale):
    """[(time, left hand, right hand, hips)] in game cm: X forward, Y right, Z up."""
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    out = []
    for i in range(int(seq.get_play_length() / STEP) + 1):
        pose = POSE.get_anim_pose_at_time(seq, min(i * STEP, seq.get_play_length()), opts)
        at = [POSE.get_bone_pose(pose, b, WORLD).translation for b in ("hand_l", "hand_r", "pelvis")]
        out.append((i * STEP, *[(v.y * scale, -v.x * scale, v.z * scale) for v in at]))
    return out


def dist(a, b):
    return sum((x - y) ** 2 for x, y in zip(a, b)) ** 0.5


def contact(rows, how):
    early = [r for r in rows if 0.1 < r[0] < rows[-1][0] * 0.75]
    mid = lambda r: tuple((x + y) / 2 for x, y in zip(r[1], r[2]))
    if how == "stretch":  # hands furthest from the hips, sideways
        return max(early, key=lambda r: abs(mid(r)[1] - r[3][1]))[0]
    if how == "low":
        return min(early, key=lambda r: mid(r)[2])[0]
    if how == "high":
        return max(early, key=lambda r: mid(r)[2])[0]
    speed = [(dist([p - h for p, h in zip(b[2], b[3])], [p - h for p, h in zip(a[2], a[3])]), b[0]) for a, b in zip(early, early[1:])]
    return max(speed)[1] - 0.1  # it leaves the hand on the way up to that, not after


for ch, (mesh_path, scale) in MESH.items():
    mesh = unreal.load_asset(mesh_path)
    mirrored(unreal.load_asset("%s/AS_%s_%s" % (CLIPS, ch, MIRROR)), mesh)
    made = {}
    for prop, (name, clip, how) in MOVES.items():
        m, seq = montage("AM_%s_%s" % (ch, name), "%s/AS_%s_%s" % (CLIPS, ch, clip))
        rows = path_of(seq, mesh, scale)
        t = contact(rows, how)
        LIB.remove_animation_notify_events_by_name(m, "KickContact")
        if "Kick" not in [str(n) for n in LIB.get_animation_notify_track_names(m)]:
            LIB.add_animation_notify_track(m, "Kick")
        LIB.add_animation_notify_event(m, "Kick", t, unreal.SoccerKickContactNotify)
        save(m)
        made[prop] = m
        r = min(rows, key=lambda q: abs(q[0] - t))
        log("%s %s: %.2f s, contact %.2f, hands L %s R %s, hips %s, root motion %s" % (ch, name, seq.get_play_length(), t,
            *[tuple(round(v) for v in p) for p in r[1:]], LIB.is_root_motion_enabled(seq)))
        log("  path " + " ".join("%.1f:%d,%d,%d/%d,%d,%d" % (q[0], *q[1], *q[2]) for q in rows[::6]))
    bp = unreal.load_asset("/Game/Characters/Player/BP_%s_Player" % ch)
    cdo = unreal.get_default_object(bp.generated_class())
    for prop, value in list(made.items()) + [("keeper_ready_anim", unreal.load_asset(READY % ch))]:
        assert value, prop
        cdo.set_editor_property(prop, value)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    for prop, m in made.items():
        assert cdo.get_editor_property(prop) == m, "%s.%s not set" % (ch, prop)
    save(bp)
log("done")
