"""QA every clip in Tools/maya_batch1.json (trimmed shot-space clip and its _RM copy). Run inside the UE editor.

Per clip it prints a 'QA|' line and a final 'QA RESULT'. All distances are divided by the character's rest pelvis
height H (Cat 21, Duck 75), so one threshold set fits both. Checks:
  floor     no contact joint (toes, ankles, hands, head, pelvis) more than 0.03 H below its floor level (ue_trim_clips.floor_levels)
  pelvis    lowest pelvis >= 0.05 H                   (pelvis not through the floor)
  pop_move  no frame-to-frame pelvis move of > 0.35 H and > 4x the median of the neighbouring frames
  pop_rot   no joint jumps over 0.9 H in world space in one frame while its neighbouring frames move under a quarter of that
            (fast kicks and swings are smooth and pass; a limb flip or a rig repositioned between camera cuts is not)
  keys      key count matches the manifest range (the whole source clip when 'frames' is null)
  rm        _RM only: frame 0 root and pelvis at the origin, facing +Y within 8 deg, root z = 0, root motion enabled,
            and UE's extract_root_track_transform at the end matches the root track we wrote
Needs the clips from ue_trim_clips.py. Set MAYA_QA_ONLY=SH07,SH23 in the environment to check some shots.
"""
import math
import os
import sys

import unreal

sys.dont_write_bytecode = True  # keep Tools/__pycache__ out of the repo
sys.path.insert(0, os.path.join(unreal.Paths.project_dir(), "Tools"))
import ue_trim_clips as T  # noqa: E402

POSE, WORLD, LOCAL = T.POSE, T.WORLD, T.LOCAL
JOINTS = ["pelvis", "spine_01", "spine_03", "spine_05", "neck_01", "head", "clavicle_l", "upperarm_l", "lowerarm_l", "hand_l",
          "clavicle_r", "upperarm_r", "lowerarm_r", "hand_r", "thigh_l", "calf_l", "foot_l", "ball_l", "thigh_r", "calf_r", "foot_r", "ball_r"]
FLOOR = ["foot_l", "foot_r", "ball_l", "ball_r", "hand_l", "hand_r", "head", "pelvis"]


def angle_deg(a, b):
    """Angle between two unit quaternions."""
    d = abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w)
    return math.degrees(2 * math.acos(min(1.0, d)))


def pops(jumps, floor):
    """Frames whose jump (series[i] = change from frame i-1) is over 'floor' and over 4x the median jump of the 3 frames each side."""
    series = jumps
    bad = []
    for i in range(1, len(series)):
        around = sorted(jumps[j] for j in range(max(1, i - 3), min(len(series), i + 4)) if j != i)
        med = around[len(around) // 2] if around else 0.0
        if jumps[i] > floor and jumps[i] > 4 * max(med, 1e-6):
            bad.append(i)
    return bad


def check(anim, mesh, H, expect_keys, rm):
    opts, fps = T.pose_options(mesh), T.fps_of(anim)
    n = T.num_keys(anim)
    res = {"keys": n}
    poses = [POSE.get_anim_pose_at_time(anim, min(i / fps, anim.get_play_length()), opts) for i in range(n)]
    world = {b: [POSE.get_bone_pose(p, b, WORLD) for p in poses] for b in JOINTS}
    local_rot = {b: [POSE.get_bone_pose(p, b, LOCAL).rotation for p in poses] for b in JOINTS}

    levels = T.floor_levels(anim, mesh)
    res["floor"] = -max(levels[b] - world[b][i].translation.z for b in levels for i in range(n)) / H  # <= 0: deepest violation
    res["pelvis"] = min(t.translation.z for t in world["pelvis"]) / H
    move = [0.0] + [(world["pelvis"][i].translation - world["pelvis"][i - 1].translation).length() / H for i in range(1, n)]
    res["pop_move"] = [i for i in pops(move, 0.35)]
    res["max_move"] = max(move)
    rot_pops, max_rot, max_jump = [], 0.0, 0.0
    for b in JOINTS:
        turn = [0.0] + [angle_deg(local_rot[b][i - 1], local_rot[b][i]) for i in range(1, n)]
        max_rot = max(max_rot, max(turn))
        # World-space jump per joint (what the eye sees; a local quaternion can flip while the pose barely changes).
        jump = [0.0] + [(world[b][i].translation - world[b][i - 1].translation).length() / H for i in range(1, n)]
        max_jump = max(max_jump, max(jump))
        rot_pops += ["%s@%d(%.2fH)" % (b, i, jump[i]) for i in pops(jump, 0.9)]
    res["pop_rot"], res["max_rot"], res["max_jump"] = rot_pops, max_rot, max_jump
    res["ok_keys"] = expect_keys is None or n == expect_keys
    if rm:
        r0 = POSE.get_bone_pose(poses[0], "root", LOCAL).translation
        p0 = POSE.get_bone_pose(poses[0], "pelvis", LOCAL).translation
        res["rm_start"] = math.hypot(r0.x, r0.y) + math.hypot(p0.x, p0.y)
        res["rm_root_z"] = max(abs(POSE.get_bone_pose(p, "root", LOCAL).translation.z) for p in poses)
        hd = T.heading(anim, mesh, 0)
        res["rm_facing_err"] = abs((hd - T.FORWARD_YAW + 180) % 360 - 180)
        res["rm_enabled"] = unreal.AnimationLibrary.is_root_motion_enabled(anim)
        end = POSE.get_bone_pose(poses[-1], "root", LOCAL).translation
        res["rm_travel"] = math.hypot(end.x, end.y) / H
        # Unreal's own root-motion extraction must agree with the root track we wrote (what the game will apply).
        ext = unreal.AnimationLibrary.extract_root_track_transform(anim, anim.get_play_length()).translation
        res["rm_extract_err"] = math.hypot(ext.x - end.x, ext.y - end.y) / H
    return res


def verdict(r, rm):
    fails = []
    if r["floor"] < -0.03: fails.append("floor %.2fH" % r["floor"])
    if r["pelvis"] < 0.05: fails.append("pelvis %.2fH" % r["pelvis"])
    if r["pop_move"]: fails.append("pop_move@%s" % r["pop_move"][:4])
    if r["pop_rot"]: fails.append("pop_rot %s" % r["pop_rot"][:4])
    if not r["ok_keys"]: fails.append("keys")
    if rm:
        if r["rm_start"] > 0.5: fails.append("rm_start %.1f" % r["rm_start"])
        if r["rm_root_z"] > 0.01: fails.append("rm_root_z")
        if r["rm_facing_err"] > 8: fails.append("rm_facing %.0f" % r["rm_facing_err"])
        if not r["rm_enabled"]: fails.append("rm_enabled")
        if r["rm_extract_err"] > 0.02: fails.append("rm_extract %.2fH" % r["rm_extract_err"])
    return fails


def main():
    m = T.manifest()
    only = [s for s in os.environ.get("MAYA_QA_ONLY", "").split(",") if s]
    rest = {}
    bad = total = 0
    for c in m["clips"]:
        if only and c["shot"] not in only:
            continue
        ch = c["char"]
        mesh = unreal.load_asset(T.MESH[ch])
        if ch not in rest:
            ref = POSE.get_anim_pose_at_time(unreal.load_asset("%s/AS_%s_SH04_%s" % (T.OUT % ch, ch, ch)), 0.0, T.pose_options(mesh))
            rest[ch] = POSE.get_ref_bone_pose(ref, "pelvis", WORLD).translation.z
        expect = None if c["frames"] is None else c["frames"][1] - c["frames"][0] + 1
        for suffix, rm in (("", False), ("_RM", True)):
            anim = unreal.load_asset("%s/%s%s" % (T.OUT % ch, c["name"], suffix))
            total += 1
            if anim is None:
                bad += 1
                unreal.log("QA|%s%s|MISSING" % (c["name"], suffix))
                continue
            r = check(anim, mesh, rest[ch], expect if not rm else expect, rm)
            f = verdict(r, rm)
            bad += bool(f)
            unreal.log("QA|%-26s|%3d keys %5.2fs|floor %5.2fH|pelvis %4.2fH|maxjoint %4.2fH/f|maxturn %3.0fdeg|%s|%s" % (
                c["name"] + suffix, r["keys"], (r["keys"] - 1) / T.fps_of(anim), r["floor"], r["pelvis"], r["max_jump"], r["max_rot"],
                ("travel %.1fH facing_err %.1fdeg" % (r["rm_travel"], r["rm_facing_err"])) if rm else "", "PASS" if not f else "FAIL " + "; ".join(f)))
    unreal.log("QA RESULT: %d/%d assets pass" % (total - bad, total))


if __name__ == "__main__":
    main()
