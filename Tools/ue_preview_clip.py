"""Build /Game/Maps/Test_<SHOT>: MetaHumans at the origin playing a retargeted Maya shot.

Each actor is offset so its clip ENDS at the origin (where the contact happens), framed by PreviewCamera.
Run inside the UE editor. Set SHOT (or the MAYA_SHOT environment variable) to preview another shot; the clips come from Tools/maya_batch1.json.
A shot with several clips per character plays the first one; set CLIP (or MAYA_CLIP) to a clip name such as AS_Cat_Fall_01 to pick.
Set MAYA_SHOTS=SH05,SH06 to build several maps in one editor session (batch 2). With MAYA_MANIFEST=maya_batch2.json every clip in the shot is spawned.
"""
import json
import os

import unreal

SHOT = os.environ.get("MAYA_SHOT", "SH04")
CLIP = os.environ.get("MAYA_CLIP")
MANIFEST_NAME = os.environ.get("MAYA_MANIFEST", "maya_batch1.json")
ALL_CLIPS = MANIFEST_NAME.startswith("maya_batch2")
CAST = {
    "Cat": "/Game/MetaHumans/Cat_MH1/BP_Cat_MH1",
    "Duck": "/Game/MetaHumans/Duck_MH/BP_Duck_MH",
    # Cheetah clips are retargeted onto the Cat MetaHuman skeleton (the referee body).
    "Cheetah": "/Game/MetaHumans/Cat_MH1/BP_Cat_MH1",
}

les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
manifest = json.load(open(os.path.join(unreal.Paths.project_dir(), "Tools", MANIFEST_NAME)))["clips"]


def spawn(cls, loc=(0, 0, 0), pitch=0, yaw=0):
    return eas.spawn_actor_from_class(cls, unreal.Vector(*loc), unreal.Rotator(pitch=pitch, yaw=yaw, roll=0))


def build(shot):
    les.new_level("/Game/Maps/Test_" + shot)
    floor = spawn(unreal.StaticMeshActor)
    floor.static_mesh_component.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Plane"))
    floor.set_actor_scale3d(unreal.Vector(60, 60, 1))
    spawn(unreal.DirectionalLight, (0, 0, 500), pitch=-45, yaw=-30).light_component.set_atmosphere_sun_light(True)
    spawn(unreal.SkyAtmosphere)
    spawn(unreal.SkyLight).light_component.set_real_time_capture(True)

    if ALL_CLIPS:
        entries = [c for c in manifest if c["shot"] == shot and (CLIP is None or c["name"] == CLIP)]
    else:
        entries = []
        for ch in CAST:
            hits = [c for c in manifest if c["shot"] == shot and c["char"] == ch and (CLIP is None or c["name"] == CLIP)]
            if hits:
                entries.append(hits[0])

    used = {}
    for clip in entries:
        ch = clip["char"]
        bp = CAST.get(ch)
        if not bp:
            unreal.log_warning("PREVIEW no blueprint for %s" % ch)
            continue
        anim = unreal.load_asset("/Game/Animations/Maya/%s/%s" % (ch, clip["name"]))
        if anim is None:
            unreal.log_warning("PREVIEW missing %s" % clip["name"])
            continue
        end = unreal.AnimationLibrary.get_bone_pose_for_time(anim, "pelvis", anim.get_play_length(), False).translation
        slot = used.get(ch, 0)
        used[ch] = slot + 1
        actor = spawn(unreal.load_asset(bp).generated_class(), (-end.x + slot * 150.0, -end.y, 0))
        actor.set_actor_label(ch if ch == "Cheetah" or slot else bp.rsplit("/", 1)[-1])
        if slot:
            actor.set_actor_label("%s_%d" % (ch, slot + 1))
        body = [c for c in actor.get_components_by_class(unreal.SkeletalMeshComponent) if c.get_name() == "Body"][0]
        body.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
        body.set_editor_property("animation_data", unreal.SingleAnimationPlayData(anim_to_play=anim, saved_looping=True, saved_playing=True))
        unreal.log("PREVIEW %s plays %s (%.2fs, %d frames)" % (
            actor.get_actor_label(), clip["name"], anim.get_play_length(), unreal.AnimationLibrary.get_num_frames(anim)))

    # The card prop, when this is a batch-2 map, so its pivot and materials can be checked in the same level.
    if ALL_CLIPS:
        card = unreal.load_asset("/Game/Props/Card/SM_Card")
        if card:
            prop = spawn(unreal.StaticMeshActor, (120, 0, 0))
            prop.static_mesh_component.set_static_mesh(card)
            prop.set_actor_label("SM_Card")

    spawn(unreal.CameraActor, (0, 700, 180), pitch=-10, yaw=-90).set_actor_label("PreviewCamera")
    les.save_current_level()
    unreal.log("PREVIEW saved Test_%s" % shot)


shots = [s for s in os.environ.get("MAYA_SHOTS", "").split(",") if s] or [SHOT]
for s in shots:
    build(s)
