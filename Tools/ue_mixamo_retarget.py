"""Import the Mixamo pack and retarget it to the Cat and Duck MetaHumans (SEN-98).

Input: MIXAMO_DIR with the skinned 'X Bot.fbx' (T-pose, With Skin) and the 'X Bot@<Clip>.fbx' downloads (Without Skin),
and SOCCER_DIR with Mixamo's "Soccer Game Pack" for X Bot ('<clip>.fbx', all on the same X Bot rig).
Output:
  /Game/Animations/Mixamo/Source/                    X Bot mesh, skeleton and raw clips
  /Game/Retarget/Mixamo/                             IK_Mixamo, IK_<Char>, RTG_Mixamo_to_<Char>
  /Game/Animations/Mixamo/<Group>/AS_<Char>_<Action> clips on metahuman_base_skel

Both bodies share metahuman_base_skel, but not proportions (Cat pelvis 21 cm, Duck 75 cm), and a retargeted clip
bakes pelvis height and stride. So each character gets its own set, like the Maya pipeline (AS_Cat_*, AS_Duck_*).

Run inside the UE editor, or headless:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_mixamo_retarget.py
Re-running reimports and rebuilds everything. Set MIXAMO_DIR in the environment to override the input folder.
"""
import os
import stat

import unreal

MIXAMO_DIR = os.environ.get("MIXAMO_DIR", r"C:/Projects/soccer-game-ref/mixamo")
SOCCER_DIR = os.environ.get("SOCCER_DIR", r"C:/Projects/soccer-game-ref/mixamo-soccer")
CHARACTER_FBX = "X Bot.fbx"
SOURCE = "/Game/Animations/Mixamo/Source"
RT = "/Game/Retarget/Mixamo"
OUT = "/Game/Animations/Mixamo"
CHARACTERS = {  # the body meshes BP_Cat_MH1 and BP_Duck_MH use
    "Cat": "/Game/Cat_Mdl/2N/body_lod0",
    "Duck": "/Game/MetaHumans/Duck_MH/Body/SKM_Duck_MH_BodyMesh",
}
CALIBRATION_CLIP = "Jog"
FOOT_LIFT = {"Cat": 1.0}  # body-mesh units (x2.2 in game for the Cat) added to the foot IK goals (Cat toes sank ~2 cm below the floor in game)

# Mixamo download name -> (group, action).
CLIPS = {
    "Idle": ("Locomotion", "Idle"),
    "Standard Walk": ("Locomotion", "Walk"),
    "Jog Forward": ("Locomotion", "Jog"),
    "Fast Run": ("Locomotion", "Sprint"),
    "Jog Strafe Left": ("Locomotion", "StrafeL"),
    "Jog Strafe Right": ("Locomotion", "StrafeR"),
    "Jog Backward": ("Locomotion", "JogBack"),
    "Left Turn 90": ("Locomotion", "Turn90L"),
    "Right Turn 90": ("Locomotion", "Turn90R"),
    "Dribble": ("Ball", "Dribble"),
    "Soccer Pass": ("Ball", "Pass"),
    "Soccer Penalty Kick": ("Ball", "Shot"),
    "Soccer Header": ("Ball", "Header"),
    "Goalkeeper Idle": ("Ball", "GK_Idle"),
    "Goalkeeper Idle (1)": ("Ball", "GK_Idle2"),
    "Soccer Tackle": ("Combat", "SlideTackle"),
    "Shoulder Hit And Fall": ("Combat", "ShoulderHitFall"),
    "Flying Kick": ("Combat", "FlyingKick"),
    "Hit Reaction": ("Combat", "HitFront"),
    "Getting Hit": ("Combat", "HitBack"),
    "Dying Backwards": ("Combat", "FallBack"),
    "Getting Up": ("Combat", "GetUp"),
    "Writhing In Pain": ("Combat", "WrithingInPain"),
    "Pointing": ("Referee", "Point"),
    "Angry Gesture": ("Referee", "Argue"),
    "Stumble Backwards": ("Referee", "ShovedBack"),
    "Sad Walk": ("Referee", "WalkOff"),
    "Sitting Idle": ("Crowd", "SitIdle"),
    "Sitting Clap": ("Crowd", "SitClap"),
    "Sitting Angry": ("Crowd", "SitAngry"),
    "Cheering": ("Crowd", "StandCheer"),
    "Cheering (1)": ("Crowd", "StandCheer2"),
    "Victory": ("Celebrations", "Victory"),
    "Fist Pump": ("Celebrations", "FistPump"),
    "Taunt": ("Celebrations", "Taunt"),
}

# Mixamo "Soccer Game Pack" file name -> (group, action). Same clips as CLIPS are left out: jog forward/backward,
# jog strafe left/right, soccer penalty kick, goalkeeper idle; "soccer tackle (2)" is the same clip as "Soccer Tackle";
# "goalkeeper idle (2)" is the same clip as "Goalkeeper Idle (1)".
SOCCER_CLIPS = {
    "jog forward diagonal": ("Locomotion", "JogDiag"),
    "jog forward diagonal (2)": ("Locomotion", "JogDiag2"),
    "jog backward diagonal": ("Locomotion", "JogBackDiag"),
    "jog backward diagonal (2)": ("Locomotion", "JogBackDiag2"),
    "offensive idle": ("Locomotion", "OffensiveIdle"),
    "transition": ("Locomotion", "Transition"),
    "strike foward jog": ("Ball", "ShotOnRun"),
    "kick soccerball": ("Ball", "Kick"),
    "kick soccerball (2)": ("Ball", "Kick2"),
    "kick up soccerball": ("Ball", "KickUp"),
    "header soccerball": ("Ball", "Header2"),
    "header soccerball (2)": ("Ball", "Header3"),
    "kneeing soccerball": ("Ball", "Knee"),
    "kneeing soccerball (2)": ("Ball", "Knee2"),
    "receive soccerball": ("Ball", "Receive"),
    "scissor kick": ("Ball", "ScissorKick"),
    "stall soccerball": ("Ball", "Stall"),
    "stall soccerball (2)": ("Ball", "Stall2"),
    "stall soccerball (3)": ("Ball", "Stall3"),
    "stall soccerball (4)": ("Ball", "Stall4"),
    "throw in": ("Ball", "ThrowIn"),
    "goalkeeper body block": ("Goalkeeper", "GK_BodyBlock"),
    "goalkeeper body block (2)": ("Goalkeeper", "GK_BodyBlock2"),
    "goalkeeper body block (3)": ("Goalkeeper", "GK_BodyBlock3"),
    "goalkeeper catch": ("Goalkeeper", "GK_Catch"),
    "goalkeeper catch (2)": ("Goalkeeper", "GK_Catch2"),
    "goalkeeper catch (3)": ("Goalkeeper", "GK_Catch3"),
    "goalkeeper catch (4)": ("Goalkeeper", "GK_Catch4"),
    "goalkeeper directing": ("Goalkeeper", "GK_Directing"),
    "goalkeeper directing (2)": ("Goalkeeper", "GK_Directing2"),
    "goalkeeper diving save": ("Goalkeeper", "GK_DiveSave"),
    "goalkeeper diving save (2)": ("Goalkeeper", "GK_DiveSave2"),
    "goalkeeper drop kick": ("Goalkeeper", "GK_DropKick"),
    "goalkeeper miss": ("Goalkeeper", "GK_Miss"),
    "goalkeeper overhand throw": ("Goalkeeper", "GK_Throw"),
    "goalkeeper pass": ("Goalkeeper", "GK_Pass"),
    "goalkeeper placing ball": ("Goalkeeper", "GK_PlaceBall"),
    "goalkeeper placing ball (2)": ("Goalkeeper", "GK_PlaceBall2"),
    "goalkeeper scoop": ("Goalkeeper", "GK_Scoop"),
    "goalkeeper sidestep": ("Goalkeeper", "GK_Sidestep"),
    "goalkeeper sidestep (2)": ("Goalkeeper", "GK_Sidestep2"),
    "soccer tackle": ("Combat", "SlideTackle2"),
    "soccer tackle (3)": ("Combat", "SlideTackle3"),
    "soccer trip": ("Combat", "Trip"),
    "fallen idle": ("Combat", "FallenIdle"),
    "standing up": ("Combat", "StandUp"),
}
SOCCER_SKIP = {"X Bot", "jog forward", "jog backward", "jog strafe left", "jog strafe right", "soccer penalty kick",
               "goalkeeper idle", "goalkeeper idle (2)", "soccer tackle (2)"}

# The downloads are not "In Place": travel is baked onto root. Loops play in place via Force Root Lock (the
# character movement drives them); every other clip keeps root motion for montages and Motion Warping.
LOOPS = {"Idle", "Walk", "Jog", "Sprint", "StrafeL", "StrafeR", "JogBack", "Dribble", "GK_Idle", "GK_Idle2",
         "WrithingInPain", "Argue", "WalkOff", "SitIdle", "SitClap", "SitAngry", "StandCheer", "StandCheer2",
         "JogDiag", "JogDiag2", "JogBackDiag", "JogBackDiag2", "OffensiveIdle", "FallenIdle"}

# Only the arms need aligning (Mixamo T-pose vs MetaHuman A-pose). Aligning the legs rotates the Cat's splayed
# thighs ~37 degrees and lifts its feet off the floor.
ARM_BONES = ["clavicle_l", "upperarm_l", "lowerarm_l", "hand_l", "clavicle_r", "upperarm_r", "lowerarm_r", "hand_r"]

ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
EAL = unreal.EditorAssetLibrary
SRC, TGT = unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET
POSE, WORLD = unreal.AnimPoseExtensions, unreal.AnimPoseSpaces.WORLD
FPS = 30.0


def import_fbx(path, dest, name, skeleton=None):
    ui = unreal.FbxImportUI()
    ui.import_as_skeletal = True
    ui.import_materials = False
    ui.import_textures = False
    ui.import_mesh = skeleton is None
    ui.import_animations = skeleton is not None
    ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_SKELETAL_MESH if skeleton is None else unreal.FBXImportType.FBXIT_ANIMATION
    if skeleton:
        ui.skeleton = skeleton
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = dest
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.save = True
    task.options = ui
    ASSET_TOOLS.import_asset_tasks([task])
    unreal.log("MIXAMO import %s -> %s" % (os.path.basename(path), list(task.imported_object_paths)))
    return [unreal.load_asset(p) for p in task.imported_object_paths]


def get_or_create(name, path, cls, factory):
    """Reuse on rerun: retargeted clips reference these assets."""
    full = "%s/%s" % (path, name)
    if EAL.does_asset_exist(full):
        return unreal.load_asset(full)
    return ASSET_TOOLS.create_asset(name, path, cls, factory)


def build_rig(name, mesh, with_ik):
    ik = get_or_create(name, RT, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    ctl = unreal.IKRigController.get_controller(ik)
    ctl.set_skeletal_mesh(mesh)
    for ch in list(ctl.get_retarget_chains()):
        ctl.remove_retarget_chain(ch.chain_name)
    for _ in range(ctl.get_num_solvers()):
        ctl.remove_solver(0)
    for goal in list(ctl.get_all_goals()):
        ctl.remove_goal(goal.goal_name)
    assert ctl.apply_auto_generated_retarget_definition(), "No auto-characterize template matched " + mesh.get_path_name()
    if with_ik:
        assert ctl.apply_auto_fbik(), "Auto full-body IK failed for " + mesh.get_path_name()
    unreal.log("MIXAMO %s chains=%d goals=%s" % (name, len(ctl.get_retarget_chains()), [str(g.goal_name) for g in ctl.get_all_goals()]))
    return ik


def build_retargeter(char, src_rig, src_mesh, tgt_rig, tgt_mesh):
    rtg = get_or_create("RTG_Mixamo_to_" + char, RT, unreal.IKRetargeter, unreal.IKRetargetFactory())
    rc = unreal.IKRetargeterController.get_controller(rtg)
    rc.set_ik_rig(SRC, src_rig)
    rc.set_ik_rig(TGT, tgt_rig)
    rc.set_preview_mesh(SRC, src_mesh)
    rc.set_preview_mesh(TGT, tgt_mesh)
    rc.remove_all_ops()  # add_default_ops appends: without this every rerun stacks another copy of each op
    rc.add_default_ops()
    # The default stack has no IK Chains op, so Run IK Rig would solve with no goals. Feet planting needs it.
    ik_op = rc.add_retarget_op("/Script/IKRig.IKRetargetIKChainsOp")
    rc.move_retarget_op_in_stack(ik_op, rc.get_index_of_op_by_name("Run IK Rig"))
    rc.assign_ik_rig_to_all_ops(SRC, src_rig)
    rc.assign_ik_rig_to_all_ops(TGT, tgt_rig)
    rc.auto_map_chains(unreal.AutoMapChainType.EXACT, True)
    rc.reset_retarget_pose(rc.get_current_retarget_pose_name(TGT), [], TGT)
    rc.auto_align_bones(ARM_BONES, unreal.RetargetAutoAlignMethod.CHAIN_TO_CHAIN, TGT)
    # Mixamo has no root bone (hips is the root), so build MetaHuman root under the pelvis, on the ground.
    root_op = rc.get_op_controller(rc.get_index_of_op_by_name("Root Motion"))
    s = root_op.get_settings()
    s.root_motion_source = unreal.RootMotionSource.GENERATE_FROM_TARGET_PELVIS
    s.root_height_source = unreal.RootMotionHeightSource.SNAP_TO_GROUND
    root_op.set_settings(s)
    lift = FOOT_LIFT.get(char, 0.0)
    if lift:  # the Cat's toes land ~1 unit under its rest height: raise the foot goals
        goals_op = rc.get_op_controller(rc.get_index_of_op_by_name("Retarget IK Goals"))
        s = goals_op.get_settings()
        chains = list(s.chains_to_retarget)
        legs = [c for c in chains if str(c.target_chain_name) in ("LeftLeg", "RightLeg")]
        assert len(legs) == 2, "leg IK chains not found: %s" % [str(c.target_chain_name) for c in chains]
        for c in legs:
            c.static_offset = unreal.Vector(0, 0, lift)  # component space, so straight up
        s.chains_to_retarget = chains
        goals_op.set_settings(s)
    unreal.log("MIXAMO RTG_Mixamo_to_%s ops: %s" % (char, [str(rc.get_op_name(i)) for i in range(rc.get_num_retarget_ops())]))
    return rtg, rc


def set_pelvis_scale(rc, scale):
    op = rc.get_op_controller(rc.get_index_of_op_by_name("Pelvis Motion"))
    s = op.get_settings()
    s.scale_horizontal = scale
    op.set_settings(s)


def retarget(rtg, src_mesh, tgt_mesh, anims, char, group):
    inputs = unreal.IKRetargetBatchOperationInputs()
    inputs.assets_to_retarget = [EAL.find_asset_data(a.get_path_name()) for a in anims]
    inputs.source_mesh = src_mesh
    inputs.target_mesh = tgt_mesh
    inputs.ik_retarget_asset = rtg
    inputs.search = "A_XBot_"
    inputs.replace = "AS_%s_" % char
    inputs.target_path = "%s/%s" % (OUT, group)
    inputs.include_referenced_assets = False
    inputs.overwrite_existing_files = True
    return [unreal.load_asset(str(o.package_name)) for o in unreal.IKRetargetBatchOperation.run_batch_retarget(inputs)]


def track(anim, bones, mesh):
    """World positions per frame. The mesh matters: without it bone lengths come from the shared skeleton's
    reference pose (human-sized legs), not from the Cat's or Duck's body."""
    end = anim.get_play_length()
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    poses = [POSE.get_anim_pose_at_time(anim, min(i / FPS, end), opts) for i in range(int(end * FPS) + 1)]
    return [[POSE.get_bone_pose(p, b, WORLD).translation for p in poses] for b in bones]


def planted_frames(src_anim, src_mesh):
    """Frames where each source toe is on the floor (within 3 cm of its lowest point) and nearly still."""
    out = []
    for pts in track(src_anim, ["lefttoebase", "righttoebase"], src_mesh):
        floor = min(p.z for p in pts)
        out.append([i for i in range(len(pts) - 1) if pts[i].z < floor + 3 and hspeed(pts[i], pts[i + 1]) < 20])
    return out


def hspeed(a, b):
    return ((b.x - a.x) ** 2 + (b.y - a.y) ** 2) ** 0.5 * FPS


def foot_slide(anim, planted, mesh):
    """(travel speed, foot speed along travel, foot speed) on the frames where the source foot is planted.

    Root motion is included in component space, so a planted foot should read ~0 whatever the travel.
    """
    left, right, root = track(anim, ["ball_l", "ball_r", "root"], mesh)
    dx, dy = root[-1].x - root[0].x, root[-1].y - root[0].y
    dist = max(1e-3, (dx * dx + dy * dy) ** 0.5)
    along, slide = [], []
    for pts, frames in ((left, planted[0]), (right, planted[1])):
        for i in frames:
            along.append(((pts[i + 1].x - pts[i].x) * dx + (pts[i + 1].y - pts[i].y) * dy) / dist * FPS)
            slide.append(hspeed(pts[i], pts[i + 1]))
    n = max(1, len(slide))
    return dist / anim.get_play_length(), sum(along) / n, sum(slide) / n


def calibrate_loop(rtg, rc, src_mesh, tgt_mesh, src_anim, char, group, planted, base):
    """Stride varies per clip, so one pelvis scale leaves some along-travel slide on the others. Re-solve it for
    each moving loop, keep the clip, then restore the shared scale (saved on the retargeter for future clips)."""
    scale = base
    anim = retarget(rtg, src_mesh, tgt_mesh, [src_anim], char, group)[0]
    for _ in range(2):
        speed, along, _slide = foot_slide(anim, planted, tgt_mesh)
        if speed < 20:  # standing loop: nothing to match
            break
        scale *= 1.0 - along / speed
        set_pelvis_scale(rc, scale)
        anim = retarget(rtg, src_mesh, tgt_mesh, [src_anim], char, group)[0]
    set_pelvis_scale(rc, base)
    if scale != base:
        unreal.log("MIXAMO %s scale_horizontal=%.3f" % (anim.get_name(), scale))
    return anim


# --- Cat hand clearance -------------------------------------------------------------------------------------
# The Cat's arms (about 18 units of reach from a shoulder at x +-8, z 38, in body-mesh units) are shorter than its head
# is wide (x +-13, z 40-74), so Mixamo's arms-up poses (Victory, cheers, catches) end with the hands inside the head.
# Per frame, a hand inside the head volume is moved to the nearest reachable point outside it (sideways, in front of
# the face, or under the chin, which is where claps end up) and the arm is re-solved with two-bone IK in its own
# elbow plane. Only arm rotations are rewritten; frames that are already clear stay untouched.
HEADS = {"Cat": "/Game/Cat_Mdl/2N/head_lod0"}
HAND_MARGIN = 6.0  # local units added to the head radii: the hand mesh reaches past the wrist bone
LOCAL = unreal.AnimPoseSpaces.LOCAL


def _v(p):
    return (p.x, p.y, p.z)


def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def _mul(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _len(a):
    return _dot(a, a) ** 0.5


def _norm(a):
    n = _len(a)
    return _mul(a, 1.0 / n) if n > 1e-9 else (0.0, 0.0, 0.0)


def _q(q):  # unreal.Quat -> (x, y, z, w)
    return (q.x, q.y, q.z, q.w)


def _qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def _qinv(q):
    return (-q[0], -q[1], -q[2], q[3])


def _qrot(q, v):
    return _qmul(_qmul(q, (v[0], v[1], v[2], 0.0)), _qinv(q))[:3]


def _qbetween(a, b):
    """Shortest rotation taking direction a to direction b."""
    a, b = _norm(a), _norm(b)
    c, d = _cross(a, b), _dot(a, b)
    if d < -0.9999:  # opposite: any perpendicular axis
        axis = _norm(_cross(a, (1.0, 0.0, 0.0)) if abs(a[0]) < 0.9 else _cross(a, (0.0, 1.0, 0.0)))
        return (axis[0], axis[1], axis[2], 0.0)
    q = (c[0], c[1], c[2], 1.0 + d)
    n = _dot(q[:3], q[:3]) + q[3] * q[3]
    return _mul(q[:3], n ** -0.5) + (q[3] * n ** -0.5,)


def head_volume(head_mesh, body_mesh):
    """Head ellipsoid (centre, radii) in the Body's reference component space, and the head bone's reference
    transform there, so the volume can follow the head per frame. The AABB half-extents are used as radii, so the
    ellipsoid misses the box corners (above the ears); HAND_MARGIN covers that."""
    b = head_mesh.get_imported_bounds()
    radii = (b.box_extent.x + HAND_MARGIN, b.box_extent.y + HAND_MARGIN, b.box_extent.z + HAND_MARGIN)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    a = eas.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
    a.skeletal_mesh_component.set_skinned_asset_and_update(body_mesh)
    head_ref = a.skeletal_mesh_component.get_socket_transform("head", unreal.RelativeTransformSpace.RTS_COMPONENT)
    a.destroy_actor()
    return _v(b.origin), radii, head_ref


def push_out(p, centre, radii, side):
    """Exits for p (in head-reference space) onto the ellipsoid surface, as (distance moved, point): sideways on its
    own side, forward (+y, in front of the face) or down (under the chin). Empty when p is already outside."""
    q = [(p[i] - centre[i]) / radii[i] for i in range(3)]
    if q[0] ** 2 + q[1] ** 2 + q[2] ** 2 >= 1.0:
        return []
    out = []
    for axis, sign in ((0, side), (1, 1.0), (2, -1.0)):
        rest = sum(q[i] ** 2 for i in range(3) if i != axis)
        t = list(q)
        t[axis] = sign * max(0.0, 1.0 - rest) ** 0.5
        out.append((abs(t[axis] - q[axis]) * radii[axis], tuple(centre[i] + t[i] * radii[i] for i in range(3))))
    return out


def clear_hands_from_head(anim, mesh, volume):
    """Rewrite the arm rotations of the frames where a hand is inside the head volume. Returns frames fixed."""
    centre, radii, head_ref = volume
    n = unreal.AnimationLibrary.get_num_frames(anim) + 1
    end = anim.get_play_length()
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    sides = {"l": 1.0, "r": -1.0}  # Body component space: +x is the Cat's left
    chains = {s: ["clavicle_" + s, "upperarm_" + s, "lowerarm_" + s, "hand_" + s] for s in sides}
    keys = {b: [] for c in chains.values() for b in c[1:]}
    fixed = set()
    # Pass 1: per frame and side, the bone transforms and each exit's target and cost (least movement, but an exit
    # the arm can't reach costs 3x its shortfall, since the hand stops short).
    frames = []
    for i in range(n):
        pose = POSE.get_anim_pose_at_time(anim, min(i * end / max(1, n - 1), end), opts)
        head = POSE.get_bone_pose(pose, "head", WORLD)
        to_ref = unreal.MathLibrary.compose_transforms(unreal.MathLibrary.invert_transform(head), head_ref)  # comp -> head-ref space
        from_ref = unreal.MathLibrary.invert_transform(to_ref)
        frame = {}
        for s, (cla, upa, lra, hnd) in chains.items():
            cs = {b: POSE.get_bone_pose(pose, b, WORLD) for b in (cla, upa, lra, hnd)}
            loc = {b: POSE.get_bone_pose(pose, b, LOCAL) for b in (upa, lra, hnd)}
            S, E, H = _v(cs[upa].translation), _v(cs[lra].translation), _v(cs[hnd].translation)
            reach = _len(_sub(E, S)) + _len(_sub(H, E))
            exits = []
            for moved, pt in push_out(_v(to_ref.transform_location(cs[hnd].translation)), centre, radii, sides[s]):
                t = _v(from_ref.transform_location(unreal.Vector(*pt)))
                exits.append((moved + 3 * max(0.0, _len(_sub(t, S)) - reach), t))
            frame[s] = (cs, loc, exits)
        frames.append(frame)
    # One exit per run of in-head frames, so the hand slides along the head instead of popping between exits.
    choice = {}
    for s in chains:
        i = 0
        while i < n:
            if not frames[i][s][2]:
                i += 1
                continue
            j = i
            while j < n and frames[j][s][2]:
                j += 1
            best = min(range(3), key=lambda k: sum(frames[f][s][2][k][0] for f in range(i, j)))
            for f in range(i, j):
                choice[(f, s)] = best
            i = j
    # Pass 2: re-solve the arms and write every frame's local rotations.
    poles = {}  # side -> elbow direction used on the previous frame of the current run
    for i in range(n):
        for s, (cla, upa, lra, hnd) in chains.items():
            cs, loc, exits = frames[i][s]
            S, E, H = _v(cs[upa].translation), _v(cs[lra].translation), _v(cs[hnd].translation)
            r_up, r_lo, r_hd = _q(cs[upa].rotation), _q(cs[lra].rotation), _q(cs[hnd].rotation)
            if exits:
                a, b = _len(_sub(E, S)), _len(_sub(H, E))
                T = exits[choice[(i, s)]][1]
                d = min(max(_len(_sub(T, S)), abs(a - b) + 1e-3), a + b - 1e-3)
                u = _norm(_sub(T, S))
                raw = _sub(E, S)
                raw = _sub(raw, _mul(u, _dot(raw, u)))
                # A nearly straight arm has no stable bend plane: lean on the previous frame's elbow direction in
                # proportion to how straight the arm is, so the elbow turns smoothly instead of flipping.
                w = min(1.0, _len(raw) / (0.3 * a))
                prev = poles.get(s, (0.0, -1.0, -0.5))  # first frame of a run, straight arm: elbow back and down
                pole = _add(_mul(prev, 1.0 - w), _mul(_norm(raw), w))
                pole = _norm(_sub(pole, _mul(u, _dot(pole, u))))
                if _len(pole) < 0.5:  # prev lies along the new arm direction
                    pole = _norm(_sub((0.0, -1.0, -0.5), _mul(u, _dot((0.0, -1.0, -0.5), u))))
                poles[s] = pole
                cos_a = (a * a + d * d - b * b) / (2 * a * d)
                E2 = _add(S, _mul(_add(_mul(u, cos_a), _mul(pole, max(0.0, 1 - cos_a * cos_a) ** 0.5)), a))
                T2 = _add(S, _mul(u, d))
                d1 = _qbetween(_sub(E, S), _sub(E2, S))
                d2 = _qbetween(_qrot(d1, _sub(H, E)), _sub(T2, E2))
                r_up, r_lo = _qmul(d1, r_up), _qmul(d2, _qmul(d1, r_lo))  # hand keeps its component orientation
                fixed.add(i)
            else:
                poles.pop(s, None)  # a new run starts from its own elbow direction
            parent = _q(cs[cla].rotation)
            for bone, rot, par in ((upa, r_up, parent), (lra, r_lo, r_up), (hnd, r_hd, r_lo)):
                lq = _qmul(_qinv(par), rot)
                keys[bone].append((loc[bone].translation, unreal.Quat(*lq), loc[bone].scale3d))
    if fixed:
        ctl = anim.controller
        for bone, k in keys.items():
            ctl.set_bone_track_keys(bone, [x[0] for x in k], [x[1] for x in k], [x[2] for x in k])
    return len(fixed)


def hands_in_head(anim, mesh, volume):
    """Frames where a hand or middle finger is inside the head itself (radii without the margin)."""
    centre, radii, head_ref = volume
    radii = [r - HAND_MARGIN for r in radii]
    n = unreal.AnimationLibrary.get_num_frames(anim) + 1
    end = anim.get_play_length()
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    count = 0
    for i in range(n):
        pose = POSE.get_anim_pose_at_time(anim, min(i * end / max(1, n - 1), end), opts)
        to_ref = unreal.MathLibrary.compose_transforms(unreal.MathLibrary.invert_transform(POSE.get_bone_pose(pose, "head", WORLD)), head_ref)
        pts = [_v(to_ref.transform_location(POSE.get_bone_pose(pose, b + s, WORLD).translation)) for s in ("_l", "_r") for b in ("hand", "middle_02")]
        count += any(sum(((p[k] - centre[k]) / radii[k]) ** 2 for k in range(3)) < 1.0 for p in pts)
    return count


def make_outputs_writable():
    """Git LFS marks lockable .uasset files read-only after commit. Unreal then cannot overwrite them and saves
    new "<name>1" copies instead, so clear the flag on this script's own outputs (owner folders, see the README)."""
    root = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir())
    for folder in ("Animations/Mixamo", "Retarget/Mixamo"):
        for dirpath, _dirs, files in os.walk(os.path.join(root, folder)):
            for f in files:
                path = os.path.join(dirpath, f)
                os.chmod(path, os.stat(path).st_mode | stat.S_IWRITE)


def main():
    make_outputs_writable()
    char_fbx = os.path.join(MIXAMO_DIR, CHARACTER_FBX)
    if not os.path.isfile(char_fbx):
        raise RuntimeError("Missing %s: download X Bot from Mixamo once 'With Skin' (T-pose) into %s" % (CHARACTER_FBX, MIXAMO_DIR))
    on_disk = {f[len("X Bot@"):-4] for f in os.listdir(MIXAMO_DIR) if f.startswith("X Bot@") and f.endswith(".fbx")}
    for extra in sorted(on_disk - set(CLIPS)):
        unreal.log_warning("MIXAMO no mapping for 'X Bot@%s.fbx', skipped (add it to CLIPS)" % extra)
    for missing in sorted(set(CLIPS) - on_disk):
        unreal.log_warning("MIXAMO not downloaded: 'X Bot@%s.fbx'" % missing)
    files = {os.path.join(MIXAMO_DIR, "X Bot@%s.fbx" % c): v for c, v in CLIPS.items() if c in on_disk}
    soccer = {f[:-4] for f in os.listdir(SOCCER_DIR) if f.endswith(".fbx")} if os.path.isdir(SOCCER_DIR) else set()
    for extra in sorted(soccer - set(SOCCER_CLIPS) - SOCCER_SKIP):
        unreal.log_warning("MIXAMO no mapping for '%s.fbx' in SOCCER_DIR, skipped (add it to SOCCER_CLIPS)" % extra)
    for missing in sorted(set(SOCCER_CLIPS) - soccer):
        unreal.log_warning("MIXAMO soccer pack clip not found: '%s.fbx'" % missing)
    files.update({os.path.join(SOCCER_DIR, c + ".fbx"): v for c, v in SOCCER_CLIPS.items() if c in soccer})

    meshes = [o for o in import_fbx(char_fbx, SOURCE, "SKM_XBot") if isinstance(o, unreal.SkeletalMesh)]
    assert meshes, "No skeletal mesh in " + char_fbx
    xbot = meshes[0]

    raw = {}  # action -> (group, source AnimSequence)
    assert len({a for g, a in files.values()}) == len(files), "Two clips map to the same action name"
    for path, (group, action) in files.items():
        anims = [o for o in import_fbx(path, SOURCE, "A_XBot_" + action, xbot.skeleton) if isinstance(o, unreal.AnimSequence)]
        if anims:
            raw[action] = (group, anims[0])
        else:
            unreal.log_error("MIXAMO no animation imported from " + path)
    planted = {a: planted_frames(anim, xbot) for a, (g, anim) in raw.items() if a in LOOPS}

    ik_src = build_rig("IK_Mixamo", xbot, with_ik=False)
    EAL.save_loaded_asset(ik_src)
    by_group = {}
    for action, (group, anim) in raw.items():
        by_group.setdefault(group, []).append(anim)

    for char, mesh_path in CHARACTERS.items():
        mesh = unreal.load_asset(mesh_path)
        volume = head_volume(unreal.load_asset(HEADS[char]), mesh) if char in HEADS else None
        ik_tgt = build_rig("IK_" + char, mesh, with_ik=True)
        rtg, rc = build_retargeter(char, ik_src, xbot, ik_tgt, mesh)

        # Pelvis travel and leg stride scale by different ratios on these proportions, so the feet slide.
        # Scale the pelvis until the planted foot stops moving along the travel direction on the calibration clip.
        cal_group, cal_anim = raw[CALIBRATION_CLIP]
        scale = 1.0
        for _ in range(3):
            set_pelvis_scale(rc, scale)
            speed, along, _slide = foot_slide(retarget(rtg, xbot, mesh, [cal_anim], char, cal_group)[0], planted[CALIBRATION_CLIP], mesh)
            scale *= 1.0 - along / speed
        set_pelvis_scale(rc, scale)
        unreal.log("MIXAMO %s pelvis scale_horizontal=%.3f" % (char, scale))
        for a in (ik_tgt, rtg):
            EAL.save_loaded_asset(a)

        for group, anims in sorted(by_group.items()):
            for anim in retarget(rtg, xbot, mesh, anims, char, group):
                action = anim.get_name()[len("AS_%s_" % char):]
                loop = action in LOOPS
                if loop and planted.get(action) and any(planted[action]):
                    anim = calibrate_loop(rtg, rc, xbot, mesh, raw[action][1], char, group, planted[action], scale)
                if volume:
                    fixed = clear_hands_from_head(anim, mesh, volume)
                    if fixed:
                        unreal.log("MIXAMO %s hands moved out of the head on %d frames" % (anim.get_name(), fixed))
                anim.set_editor_property("enable_root_motion", not loop)
                anim.set_editor_property("force_root_lock", loop)
                EAL.save_loaded_asset(anim)
                report(anim, loop, planted.get(action), mesh, volume)


def report(anim, loop, planted, mesh, volume=None):
    left, right, root = track(anim, ["ball_l", "ball_r", "root"], mesh)
    line = "MIXAMO out %-26s %s %5.2fs root_z=%4.1f toe_floor=%4.1f/%4.1f" % (
        anim.get_name(), "loop" if loop else "act ", anim.get_play_length(), root[0].z, min(p.z for p in left), min(p.z for p in right))
    if planted and any(planted):
        speed, along, slide = foot_slide(anim, planted, mesh)
        line += " speed=%4.0fcm/s slide=%3.0fcm/s along=%+4.1fcm/s" % (speed, slide, along)
        if speed > 20:  # a percentage of ~0 travel means nothing
            line += " (%2.0f%% of speed)" % (100 * slide / speed)
    if volume:
        inside = hands_in_head(anim, mesh, volume)
        if inside:
            line += " HANDS_IN_HEAD=%d frames" % inside
    unreal.log(line)


main()
