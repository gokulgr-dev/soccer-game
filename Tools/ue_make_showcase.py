"""Build /Game/Maps/Showcase: floor, sun/sky, and the team MetaHumans. Run inside the UE editor."""
import unreal

MAP = "/Game/Maps/Showcase"
CHARACTERS = [
    ("/Game/MetaHumans/Cat_MH1/BP_Cat_MH1", -150),
    ("/Game/MetaHumans/Duck_MH/BP_Duck_MH", 0),
    ("/Game/MetaHumans/Duck_MH/BP_Duck_MH_Outfit_1", 150),
]
CELEBRATION = "/Game/Animations/03_AA_Soccer_Player_Celebration_04_Anim"

les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les.new_level(MAP)


def spawn(cls, loc=(0, 0, 0), rot=(0, 0, 0)):  # rot = (pitch, yaw, roll)
    return eas.spawn_actor_from_class(cls, unreal.Vector(*loc), unreal.Rotator(pitch=rot[0], yaw=rot[1], roll=rot[2]))


floor = spawn(unreal.StaticMeshActor)
floor.static_mesh_component.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Plane"))
floor.set_actor_scale3d(unreal.Vector(40, 40, 1))
sun = spawn(unreal.DirectionalLight, (0, 0, 500), (-40, -30, 0))
sun.light_component.set_atmosphere_sun_light(True)
spawn(unreal.SkyAtmosphere)
spawn(unreal.SkyLight).light_component.set_real_time_capture(True)
spawn(unreal.ExponentialHeightFog)

anim = unreal.load_asset(CELEBRATION)
for path, y in CHARACTERS:
    bp = unreal.load_asset(path)
    if not bp:
        unreal.log_error("SHOWCASE missing " + path)
        continue
    actor = spawn(bp.generated_class(), (0, y, 0), (0, -90, 0))
    actor.set_actor_label(path.rsplit("/", 1)[-1])
    unreal.log("SHOWCASE placed " + path)
    if "Outfit" not in path and "Duck" in path and anim:
        for c in actor.get_components_by_class(unreal.SkeletalMeshComponent):
            if c.get_name() == "Body":
                c.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
                c.set_editor_property("animation_data", unreal.SingleAnimationPlayData(anim_to_play=anim, saved_looping=True, saved_playing=True))
                unreal.log("SHOWCASE celebration on Duck")

cam = spawn(unreal.CameraActor, (450, 0, 160), (-8, 180, 0))
cam.set_actor_label("ShowcaseCamera")
les.save_current_level()
unreal.log("SHOWCASE saved " + MAP)
