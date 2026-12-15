"""Trim the retargeted Maya clips to their action and make a root-motion copy of each (Tools/maya_batch1.json).

Run inside the UE editor after ue_import_maya.py + ue_retarget_setup.py. For every manifest clip it writes, next to the
source AS_<Char>_<src>:
  AS_<Char>_<Action>_<NN>      the source cropped to 'frames' (shot space, as animated: for previewing)
  AS_<Char>_<Action>_<NN>_RM   gameplay copy: horizontal pelvis travel moved onto the 'root' bone, the clip rotated so
                               frame 0 faces +Y (the MetaHuman mesh's forward) and starts at the origin, root motion on.
Both copies also get a smoothed pelvis lift where the retargeted legs reach below the floor (floor_lift).
Re-running rewrites the same assets. Source clips are never changed. After MAYA_REIMPORT=1 (which replaces the
source clips) re-run this script so the trimmed and _RM copies are rebuilt from them.
"""
import json
import math
import os

import unreal

POSE, WORLD, LOCAL = unreal.AnimPoseExtensions, unreal.AnimPoseSpaces.WORLD, unreal.AnimPoseSpaces.LOCAL
EAL = unreal.EditorAssetLibrary
MESH = {"Cat": "/Game/Cat_Mdl/2N/body_lod0", "Cheetah": "/Game/Cat_Mdl/2N/body_lod0", "Duck": "/Game/MetaHumans/Duck_MH/Body/SKM_Duck_MH_BodyMesh"}
OUT = "/Game/Animations/Maya/%s"
FORWARD_YAW = 90.0  # mesh space: the MetaHuman skeleton faces +Y
MANIFEST = os.environ.get("MAYA_MANIFEST", "maya_batch1.json")
RM_ONLY = MANIFEST != "maya_batch1.json"  # batch 2 clips are Asmita's full-shot assets: add the _RM copy, leave the source named clip alone


def log(msg):
    unreal.log("TRIM " + msg)


def manifest():
    return json.load(open(os.path.join(unreal.Paths.project_dir(), "Tools", MANIFEST)))


def pose_options(mesh):
    """The mesh matters: without it bone lengths come from the shared skeleton's human-sized reference pose."""
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    return opts


def num_keys(anim):
    return int(round(anim.get_play_length() * fps_of(anim))) + 1


def fps_of(anim):
    return 25.0  # Maya 'pal' time unit; the FBX is baked per frame at this rate (checked against get_play_length in trim())


def floor_levels(anim, mesh):
    """Lowest height each contact joint may reach (component space = floor at 0): the toes and ankles at their
    standing-pose height (ankles at half of it, so a pointed foot may drop), hands and head on the floor, pelvis 5% of its height up."""
    pose = POSE.get_anim_pose_at_time(anim, 0.0, pose_options(mesh))
    ref = lambda b: POSE.get_ref_bone_pose(pose, b, WORLD).translation.z
    levels = {b: ref(b) for b in ("ball_l", "ball_r")}
    levels.update({b: 0.5 * ref(b) for b in ("foot_l", "foot_r")})
    levels.update({b: 0.0 for b in ("hand_l", "hand_r", "head")})
    levels["pelvis"] = 0.05 * ref("pelvis")
    return levels


def read_local(anim, mesh, bones, i0, i1, heights=()):
    """Local-space (translation, rotation, scale) per bone for source frames i0..i1 inclusive, and the component-space
    height of each bone in 'heights' per frame."""
    opts, fps = pose_options(mesh), fps_of(anim)
    keys, z = {b: [] for b in bones}, {b: [] for b in heights}
    for i in range(i0, i1 + 1):
        pose = POSE.get_anim_pose_at_time(anim, min(i / fps, anim.get_play_length()), opts)
        for b in bones:
            t = POSE.get_bone_pose(pose, b, LOCAL)
            keys[b].append((t.translation, t.rotation, t.scale3d))
        for b in heights:
            z[b].append(POSE.get_bone_pose(pose, b, WORLD).translation.z)
    return keys, z


def floor_lift(z, levels, k=3):
    """Per-frame pelvis lift that keeps every contact joint at or above its floor level. The need is widened by k frames
    each way and averaged over that window, so the lift eases in and out (it is never less than the need)."""
    n = len(next(iter(z.values())))
    need = [max(0.0, max(levels[b] - z[b][i] for b in z)) for i in range(n)]
    wide = [max(need[max(0, i - k):i + k + 1]) for i in range(n)]
    return [sum(wide[max(0, i - k):i + k + 1]) / len(wide[max(0, i - k):i + k + 1]) for i in range(n)]


def write_keys(anim, keys):
    """Replace every bone track of anim with keys (equal-length lists), resizing the clip to fit."""
    n = len(next(iter(keys.values())))
    ctl = anim.controller
    ctl.open_bracket("SEN-101 trim")
    ctl.set_number_of_frames(unreal.FrameNumber(n - 1))
    for bone, k in keys.items():
        ctl.set_bone_track_keys(bone, [x[0] for x in k], [x[1] for x in k], [x[2] for x in k])
    ctl.close_bracket()
    assert abs(anim.get_play_length() - (n - 1) / fps_of(anim)) < 1e-3, (anim.get_name(), anim.get_play_length(), n)


def qmul(a, b):
    """Hamilton product a*b (b first, then a), UE quaternion convention."""
    return unreal.Quat(
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z)


def heading(anim, mesh, i0, count=3):
    """Yaw (deg) the character faces over its first frames: the hip line (thigh_l - thigh_r) turned a quarter turn.
    Falls back to foot->toe when the hip line is near vertical (lying on its side)."""
    opts, fps = pose_options(mesh), fps_of(anim)
    fx = fy = 0.0
    for i in range(i0, min(i0 + count, num_keys(anim))):
        pose = POSE.get_anim_pose_at_time(anim, min(i / fps, anim.get_play_length()), opts)
        w = lambda b: POSE.get_bone_pose(pose, b, WORLD).translation
        lat = w("thigh_l") - w("thigh_r")
        x, y = -lat.y, lat.x
        if math.hypot(x, y) < 0.3 * lat.length():
            toe = (w("ball_l") + w("ball_r")) * 0.5 - (w("foot_l") + w("foot_r")) * 0.5
            x, y = toe.x, toe.y
            log("  facing fallback (hips vertical) at frame %d" % i)
        n = math.hypot(x, y) or 1.0
        fx, fy = fx + x / n, fy + y / n
    return math.degrees(math.atan2(fy, fx))


def root_motion_keys(anim, mesh, keys, i0):
    """keys (local, from read_local) -> same keys with the pelvis' horizontal travel moved onto 'root'. anim/i0 locate frame 0."""
    theta = FORWARD_YAW - heading(anim, mesh, i0)
    turn = unreal.Transform(unreal.Vector(), unreal.Rotator(0, 0, theta), unreal.Vector(1, 1, 1))
    turn_q = unreal.Rotator(0, 0, theta).quaternion()
    p0 = keys["pelvis"][0][0]  # root is identity in these clips, so the pelvis' local translation is its component-space position
    root_k, pelvis_k = [], []
    for t, q, s in keys["pelvis"]:
        d = turn.transform_location(unreal.Vector(t.x - p0.x, t.y - p0.y, 0.0))
        root_k.append((unreal.Vector(d.x, d.y, 0.0), unreal.Quat(0, 0, 0, 1), unreal.Vector(1, 1, 1)))
        pelvis_k.append((unreal.Vector(0.0, 0.0, t.z), qmul(turn_q, q), s))
    out = dict(keys)
    out["root"], out["pelvis"] = root_k, pelvis_k
    return out, theta


def get_or_duplicate(src, name, dest):
    path = "%s/%s" % (dest, name)
    if EAL.does_asset_exist(path):
        return unreal.load_asset(path)
    return unreal.AssetToolsHelpers.get_asset_tools().duplicate_asset(name, dest, src)


def process(clip, shots):
    ch, dest = clip["char"], OUT % clip["char"]
    src = unreal.load_asset("%s/AS_%s_%s" % (dest, ch, clip["src"]))
    if src is None:
        log("MISSING source for %s: AS_%s_%s" % (clip["name"], ch, clip["src"]))
        return False
    mesh = unreal.load_asset(MESH[ch])
    nk = num_keys(src)
    assert abs(unreal.AnimationLibrary.get_num_frames(src) / src.get_play_length() - fps_of(src)) < 0.05, "fps is not 25 for " + src.get_name()
    if clip["frames"] is None:
        i0, i1 = 0, nk - 1
    else:
        start = shots[clip["shot"]]["start"]
        i0, i1 = clip["frames"][0] - start, clip["frames"][1] - start
    if not (0 <= i0 < i1 <= nk - 1):
        log("BAD RANGE for %s: frames %s -> keys %d..%d of %d" % (clip["name"], clip["frames"], i0, i1, nk))
        return False
    bones = [str(n) for n in unreal.AnimationLibrary.get_animation_track_names(src)]
    levels = floor_levels(src, mesh)
    keys, z = read_local(src, mesh, bones, i0, i1, levels)
    # The retargeted legs reach a little past the floor (Cat toes down to -5 cm); lift the pelvis so no contact joint does.
    # Root is identity in these clips, so the pelvis' local z is its height.
    lift = floor_lift(z, levels)
    keys["pelvis"] = [(unreal.Vector(t.x, t.y, t.z + up), q, s) for (t, q, s), up in zip(keys["pelvis"], lift)]
    pelvis_h = levels["pelvis"] / 0.05
    if max(lift) > 0.25 * pelvis_h:
        log("WARNING %s: floor lift up to %.1f cm (%.0f%% of pelvis height), check the clip" % (clip["name"], max(lift), 100 * max(lift) / pelvis_h))

    if not RM_ONLY:
        trimmed = get_or_duplicate(src, clip["name"], dest)
        write_keys(trimmed, keys)
        EAL.save_loaded_asset(trimmed)

    rm = get_or_duplicate(src, clip["name"] + "_RM", dest)
    rm_keys, theta = root_motion_keys(src, mesh, keys, i0)
    write_keys(rm, rm_keys)
    unreal.AnimationLibrary.set_root_motion_enabled(rm, True)
    EAL.save_loaded_asset(rm)
    log("%s: source %s keys %d..%d -> %d keys (%.2fs), floor lift max %.1f cm, turned %.0f deg for root motion" % (
        clip["name"], clip["src"], i0, i1, i1 - i0 + 1, (i1 - i0) / fps_of(src), max(lift), theta))
    return True


def main():
    m = manifest()
    names = [c["name"] for c in m["clips"]]
    assert len(names) == len(set(names)), "duplicate clip names in the manifest"
    ok = []
    for c in m["clips"]:
        try:
            ok.append(process(c, m["shots"]))
        except Exception as e:  # one bad clip must not stop the batch; re-running rewrites the same assets
            log("FAILED %s: %r" % (c["name"], e))
            ok.append(False)
    log("done: %d/%d clips" % (sum(ok), len(ok)))


if __name__ == "__main__":
    main()
