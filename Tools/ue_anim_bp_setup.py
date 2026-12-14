"""SEN-100: locomotion blend spaces, stand-in montages, ABP_SoccerPlayer shell and the player Blueprints.

Run headless with the editor CLOSED (it creates assets and compiles Blueprints that a running editor may hold):
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_anim_bp_setup.py

After a rerun, run Tools/ue_fix_blendspace.py: it lays the samples out on a grid and builds the blend space triangulation (without it the characters slide in the reference pose).
Safe to rerun: blend space samples and montage settings are rewritten, Blueprints are reused, not duplicated again.
The ABP's anim graph is NOT built here (Python can't place anim graph nodes); it is wired through the editor MCP.

What it does
- BS_<Char>_Locomotion: X = Direction (-180..180, + is right), Y = Speed in that character's natural in-game cm/s.
  Each clip is placed where it actually travels: speed and heading are measured from the root bone, which carries
  the baked travel (the loops play in place through Force Root Lock). The Cat's x2.2 mesh scale is included.
- AM_<Char>_Barge, AM_<Char>_Celebration, AM_<Char>_Shot (FullBody) and AM_<Char>_Pass (UpperBody) with Inertialization
  blends. Sources come from SOURCES: the Maya _RM clips (SEN-101, SEN-152), except the Duck celebration, which is the
  client's Duck_MH_01 Celebration_04 (no Maya shot has a Duck celebrating).
- ABP_SoccerPlayer: parent USoccerAnimInstance, skeleton metahuman_base_skel.
- BP_<Char>_Player: a copy of BP_Cat_MH1 / BP_Duck_MH reparented to ASoccerCharacter, so every socket, the Face
  AnimClass, HeadAnchor and the Cat's x2.2 Root stay as built. Body runs ABP_SoccerPlayer; Root sits at the
  capsule's feet facing +X; the class defaults get the blend space, AnimSpeedScale and montages.
"""
import math
import unreal

EAL = unreal.EditorAssetLibrary
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
POSE, WORLD = unreal.AnimPoseExtensions, unreal.AnimPoseSpaces.WORLD
SUBOBJ = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
SDL = unreal.SubobjectDataBlueprintFunctionLibrary

SKELETON = "/Game/MetaHumans/Common/Female/Medium/NormalWeight/Body/metahuman_base_skel"
LOCO = "/Game/Animations/Mixamo/Locomotion"
OUT = "/Game/Characters"
CAPSULE_HALF_HEIGHT = 90.0  # must match ASoccerCharacter's constructor

CHARS = {
    # mesh scale: the Cat's MetaHuman Root is scaled x2.2 (SEN-98), so its clips travel 2.2x their raw root speed
    "Cat": {"bp": "/Game/MetaHumans/Cat_MH1/BP_Cat_MH1", "mesh": "/Game/Cat_Mdl/2N/body_lod0", "scale": 2.2,
            "team": unreal.Team.CAT},
    "Duck": {"bp": "/Game/MetaHumans/Duck_MH/BP_Duck_MH", "mesh": "/Game/MetaHumans/Duck_MH/Body/SKM_Duck_MH_BodyMesh",
             "scale": 1.0, "team": unreal.Team.DUCK},
}
MIXAMO = "/Game/Animations/Mixamo"
MAYA = "/Game/Animations/Maya"
# Montage sources. Maya clips are the _RM copies (frame 0 at the origin facing +Y, travel on root); the raw shot-space
# clips would carry the mesh away from its capsule. Both barges come from SH23 (a matched pair, 1.9 s); the Cat shot is
# SH01's kick toward goal (1.1 s); the Cat celebration is SH33 (3.6 s, runs into the 3 s CelebrationSeconds freeze).
# SEN-152 batch 1b: no Maya shot holds a Duck celebration, so the Duck uses a root-motion copy of the client's Duck_MH_01
# Celebration_04 (duck_celebration_copy() below makes it). The
# Cat pass (SH35), Duck shot (SH18) and Duck pass (SH15, the duck plays the ball on) are the nearest film moves; they are
# not dedicated gameplay clips. To change a source: delete the AM_*.uasset (editor closed) and rerun.
SOURCES = {
    "Cat": {
        "Barge": MAYA + "/Cat/AS_Cat_Barge_03_RM",
        "Celebration": MAYA + "/Cat/AS_Cat_Celebrate_05_RM",
        "Shot": MAYA + "/Cat/AS_Cat_Shot_01_RM",
        "Pass": MAYA + "/Cat/AS_Cat_Pass_01_RM",
    },
    "Duck": {
        "Barge": MAYA + "/Duck/AS_Duck_Barge_04_RM",
        "Celebration": MAYA + "/Duck/AS_Duck_Celebrate_RM",
        "Shot": MAYA + "/Duck/AS_Duck_Shot_01_RM",
        "Pass": MAYA + "/Duck/AS_Duck_Pass_01_RM",
    },
}
MOVING = ["Walk", "Jog", "Sprint", "StrafeL", "StrafeR", "JogBack", "JogDiag", "JogDiag2", "JogBackDiag", "JogBackDiag2"]
GAMEPLAY_REFERENCE = "Duck"  # both teams move at the Duck's natural speeds; the Cat's play rate makes up the difference
ARCADE_SPRINT_SPEED = 600.0  # keep equal to ASoccerCharacter::SprintSpeed


def save(asset):
    assert EAL.save_loaded_asset(asset, only_if_is_dirty=False), "save failed: " + asset.get_path_name()


def get_or_create(name, path, cls, factory):
    full = "%s/%s" % (path, name)
    if EAL.does_asset_exist(full):
        return unreal.load_asset(full)
    return ASSET_TOOLS.create_asset(name, path, cls, factory)


def travel(anim, mesh, scale):
    """(speed cm/s, heading deg) of the clip's root travel, in the actor frame (+X forward, + heading = right).
    MetaHuman meshes face +Y and sit in the actor at yaw -90: mesh +Y is forward, mesh -X is right."""
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    end = anim.get_play_length()
    a = POSE.get_bone_pose(POSE.get_anim_pose_at_time(anim, 0.0, opts), "root", WORLD).translation
    b = POSE.get_bone_pose(POSE.get_anim_pose_at_time(anim, end, opts), "root", WORLD).translation
    fwd, right = (b.y - a.y), -(b.x - a.x)
    return math.hypot(fwd, right) / end * scale, math.degrees(math.atan2(right, fwd))


def build_blend_space(char, cfg, mesh):
    f = unreal.BlendSpaceFactoryNew()
    f.set_editor_property("target_skeleton", unreal.load_asset(SKELETON))
    bs = get_or_create("BS_%s_Locomotion" % char, OUT + "/Locomotion", unreal.BlendSpace, f)

    points, speeds = [], {}
    for clip in MOVING:
        anim = unreal.load_asset("%s/AS_%s_%s" % (LOCO, char, clip))
        speed, heading = travel(anim, mesh, cfg["scale"])
        speeds[clip] = speed
        points.append((anim, heading, speed))
        unreal.log("SEN100 %s %-12s speed=%5.0f cm/s heading=%+5.0f deg" % (char, clip, speed, heading))
    # A backward clip measured near +-180 also covers the other end of the wrapped axis.
    for anim, heading, speed in list(points):
        if abs(abs(heading) - 180) < 15:
            points.append((anim, -180.0 if heading > 0 else 180.0, speed))
    points = [(a, max(-180.0, min(180.0, h)), s) for a, h, s in points]
    idle = unreal.load_asset("%s/AS_%s_Idle" % (LOCO, char))
    points += [(idle, x, 0.0) for x in (-180.0, -90.0, 0.0, 90.0, 180.0)]

    top = math.ceil(max(speeds.values()) / 50.0) * 50.0
    params = list(bs.get_editor_property("blend_parameters"))
    for i, (name, lo, hi, grid) in enumerate([("Direction", -180.0, 180.0, 8), ("Speed", 0.0, top, 4)]):
        p = params[i]
        p.set_editor_property("display_name", name)
        p.set_editor_property("min", lo)
        p.set_editor_property("max", hi)
        p.set_editor_property("grid_num", grid)
        p.set_editor_property("snap_to_grid", False)
    bs.set_editor_property("blend_parameters", params)

    samples = []
    for anim, x, y in points:
        s = unreal.BlendSample()
        s.set_editor_property("animation", anim)
        s.set_editor_property("sample_value", unreal.Vector(x, y, 0.0))
        s.set_editor_property("rate_scale", 1.0)
        samples.append(s)
    bs.set_editor_property("sample_data", samples)
    save(bs)
    got = len(bs.get_editor_property("sample_data"))
    if got != len(samples):
        unreal.log_error("SEN100 %s blend space kept %d of %d samples" % (char, got, len(samples)))
    return bs, speeds


def build_montage(name, source, slot="FullBody"):
    seq = unreal.load_asset(source)
    f = unreal.AnimMontageFactory()
    f.set_editor_property("source_animation", seq)
    f.set_editor_property("target_skeleton", seq.get_editor_property("skeleton"))
    full = "%s/Montages/%s" % (OUT, name)
    m = get_or_create(name, OUT + "/Montages", unreal.AnimMontage, f)
    # A factory can't re-point a montage, and the player BPs keep a deleted one alive in memory: to change a source,
    # delete the montage's .uasset with the editor closed and rerun.
    assert m.get_editor_property("slot_anim_tracks")[0].anim_track.anim_segments[0].anim_reference == seq, \
        "%s plays another clip: delete it (editor closed) and rerun" % full
    tracks = m.get_editor_property("slot_anim_tracks")
    track = tracks[0]  # array items are copies: edit, then write the item and the array back
    track.set_editor_property("slot_name", slot)
    tracks[0] = track
    m.set_editor_property("slot_anim_tracks", tracks)
    assert str(m.get_editor_property("slot_anim_tracks")[0].slot_name) == slot, name
    m.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
    m.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
    save(m)
    return m


def build_abp():
    f = unreal.AnimBlueprintFactory()
    f.set_editor_property("target_skeleton", unreal.load_asset(SKELETON))
    f.set_editor_property("parent_class", unreal.SoccerAnimInstance)
    abp = get_or_create("ABP_SoccerPlayer", OUT + "/Animation", unreal.AnimBlueprint, f)
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    save(abp)
    return abp


def template(bp, name):
    """The Blueprint's component template by variable name (same lookup as ue_mixamo_character_fix.nodes)."""
    for h in SUBOBJ.k2_gather_subobject_data_for_blueprint(bp):
        d = SUBOBJ.k2_find_subobject_data_from_handle(h)
        if SDL.is_component(d) and str(SDL.get_variable_name(d)) == name:
            return SDL.get_object(d)
    raise RuntimeError("%s has no component %s" % (bp.get_name(), name))


def build_player(char, cfg, abp, bs, scale, montages):
    path = "%s/Player/BP_%s_Player" % (OUT, char)
    bp = unreal.load_asset(path) if EAL.does_asset_exist(path) else EAL.duplicate_asset(cfg["bp"], path)
    if not isinstance(unreal.get_default_object(bp.generated_class()), unreal.SoccerCharacter):
        unreal.BlueprintEditorLibrary.reparent_blueprint(bp, unreal.SoccerCharacter)

    root = template(bp, "Root")  # keeps its own scale (x2.2 on the Cat)
    root.set_editor_property("relative_location", unreal.Vector(0.0, 0.0, -CAPSULE_HALF_HEIGHT))
    root.set_editor_property("relative_rotation", unreal.Rotator(roll=0.0, pitch=0.0, yaw=-90.0))
    body = template(bp, "Body")
    body.set_editor_property("animation_mode", unreal.AnimationMode.ANIMATION_BLUEPRINT)
    body.set_editor_property("anim_class", abp.generated_class())

    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo = unreal.get_default_object(bp.generated_class())
    cdo.set_editor_property("team", cfg["team"])
    cdo.set_editor_property("locomotion_blend_space", bs)
    cdo.set_editor_property("anim_speed_scale", scale)
    for prop, montage in montages.items():
        cdo.set_editor_property(prop, montage)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    for prop, montage in montages.items():
        assert cdo.get_editor_property(prop) == montage, "%s.%s not set" % (path, prop)
    save(bp)
    unreal.log("SEN100 %s ready: AnimSpeedScale=%.2f" % (path, scale))


def duck_celebration_copy():
    """Celebration_04 runs ~6.5 m on its root bone with root motion off, so as a montage the mesh ran away from its capsule.
    A Duck-only copy with root motion on makes the capsule follow, like the Cat's _RM celebration. The client's asset is untouched."""
    dst = SOURCES["Duck"]["Celebration"]
    if not EAL.does_asset_exist(dst):
        src = "/Game/Animations/03_AA_Soccer_Player_Celebration_04_Anim"
        assert EAL.duplicate_asset(src, dst), "could not copy " + src
    anim = unreal.load_asset(dst)
    anim.set_editor_property("enable_root_motion", True)
    save(anim)


def main():
    duck_celebration_copy()
    abp = build_abp()
    built = {}
    for char, cfg in CHARS.items():
        bs, speeds = build_blend_space(char, cfg, unreal.load_asset(cfg["mesh"]))
        src = SOURCES[char]
        montages = {
            "barge_montage": build_montage("AM_%s_Barge" % char, src["Barge"]),
            "celebration_montage": build_montage("AM_%s_Celebration" % char, src["Celebration"]),
            # Pass on UpperBody so the legs keep running; shot on FullBody.
            "pass_montage": build_montage("AM_%s_Pass" % char, src["Pass"], "UpperBody"),
            "shot_montage": build_montage("AM_%s_Shot" % char, src["Shot"]),
        }
        built[char] = (bs, speeds, montages)

    ref = built[GAMEPLAY_REFERENCE][1]
    for char, cfg in CHARS.items():
        bs, speeds, montages = built[char]
        # Average of jog and sprint ratios: the gaits the match spends its time in.
        scale = (ref["Jog"] / speeds["Jog"] + ref["Sprint"] / speeds["Sprint"]) / 2.0
        scale *= ARCADE_SPRINT_SPEED / ref["Sprint"]  # ASoccerCharacter::SprintSpeed; see Tools/ue_speed_retune.py
        build_player(char, cfg, abp, bs, scale, montages)


main()
