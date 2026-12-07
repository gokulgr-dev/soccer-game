"""Build /Game/Maps/Test_<SHOT>: Cat + Duck MetaHumans at the origin playing a retargeted Maya shot.

Each actor is offset so its clip ENDS at the origin (where the contact happens), framed by PreviewCamera.
Run inside the UE editor. Edit SHOT to preview another shot.
"""
import unreal

SHOT = "SH04"
CAST = {
    "/Game/MetaHumans/Cat_MH1/BP_Cat_MH1": "/Game/Animations/Maya/Cat",
    "/Game/MetaHumans/Duck_MH/BP_Duck_MH": "/Game/Animations/Maya/Duck",
}

les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les.new_level("/Game/Maps/Test_" + SHOT)


def spawn(cls, loc=(0, 0, 0), pitch=0, yaw=0):
    return eas.spawn_actor_from_class(cls, unreal.Vector(*loc), unreal.Rotator(pitch=pitch, yaw=yaw, roll=0))


floor = spawn(unreal.StaticMeshActor)
floor.static_mesh_component.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Plane"))
floor.set_actor_scale3d(unreal.Vector(60, 60, 1))
spawn(unreal.DirectionalLight, (0, 0, 500), pitch=-45, yaw=-30).light_component.set_atmosphere_sun_light(True)
spawn(unreal.SkyAtmosphere)
spawn(unreal.SkyLight).light_component.set_real_time_capture(True)

for bp, anim_dir in CAST.items():
    clips = [a for a in unreal.EditorAssetLibrary.list_assets(anim_dir) if SHOT in a]
    if not clips:
        unreal.log_warning("PREVIEW no %s clip in %s" % (SHOT, anim_dir))
        continue
    anim = unreal.load_asset(clips[0])
    end = unreal.AnimationLibrary.get_bone_pose_for_time(anim, "pelvis", anim.get_play_length(), False).translation
    actor = spawn(unreal.load_asset(bp).generated_class(), (-end.x, -end.y, 0))
    actor.set_actor_label(bp.rsplit("/", 1)[-1])
    body = [c for c in actor.get_components_by_class(unreal.SkeletalMeshComponent) if c.get_name() == "Body"][0]
    body.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
    body.set_editor_property("animation_data", unreal.SingleAnimationPlayData(anim_to_play=anim, saved_looping=True, saved_playing=True))
    unreal.log("PREVIEW %s plays %s (%.2fs)" % (actor.get_actor_label(), clips[0], anim.get_play_length()))

spawn(unreal.CameraActor, (0, 700, 180), pitch=-10, yaw=-90).set_actor_label("PreviewCamera")
les.save_current_level()
