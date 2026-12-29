"""SEN-200 -game capture. Does not save assets.

  UnrealEditor.exe SoccerGame.uproject /Game/Maps/L_Match -game -windowed -ResX=1920 -ResY=1080 -ForceRes
    -ExecutePythonScript=Tools/ue_stadium_verify.py -log -nosplash
STADIUM_NIGHT=1 applies the night look before the shots.
"""
import os
import time
import traceback

import unreal

LOG = []
HANDLE = None
SHOTS = []
STARTED = None
STEP = 0
NIGHT = os.environ.get("STADIUM_NIGHT") == "1"

CAMERAS = (
    ("sideline", (-7800.0, -6200.0, 2800.0), (-22.0, 38.0, 0.0)),
    ("goal_east", (6200.0, 0.0, 900.0), (-8.0, 180.0, 0.0)),
    ("goal_west", (-6200.0, 0.0, 900.0), (-8.0, 0.0, 0.0)),
    ("corner", (4200.0, 3200.0, 700.0), (-10.0, 220.0, 0.0)),
    ("pitch", (0.0, -800.0, 180.0), (-4.0, 90.0, 0.0)),
    ("high", (0.0, -200.0, 4200.0), (-70.0, 90.0, 0.0)),
)


def log(msg):
    line = "STADIUMVERIFY " + str(msg)
    LOG.append(line)
    unreal.log(line)
    try:
        path = os.path.join(unreal.Paths.project_saved_dir(), "StadiumVerify.log")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write("\n".join(LOG) + "\n")
    except OSError:
        pass


def game_world():
    try:
        world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
        if world:
            return world
    except Exception:
        pass
    return None


def apply_night(world):
    actors = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)
    for actor in actors:
        label = actor.get_actor_label()
        if label == "Sun":
            comp = actor.get_component_by_class(unreal.DirectionalLightComponent)
            if comp:
                comp.set_intensity(0.4)
        if label.startswith("Night_Flood_"):
            actor.set_actor_hidden_in_game(False)
            comp = actor.get_component_by_class(unreal.SpotLightComponent)
            if comp:
                comp.set_intensity(80000.0)
                comp.set_visibility(True)
        if label == "Night_Moon":
            actor.set_actor_hidden_in_game(False)
        if label == "Night_PostProcess":
            actor.set_actor_hidden_in_game(False)
            try:
                actor.set_editor_property("enabled", True)
            except Exception:
                pass
        if label == "MatchPostProcess":
            try:
                actor.set_editor_property("enabled", False)
            except Exception:
                pass
    log("night look applied")


def spawn_camera(world, location, rotation):
    loc = unreal.Vector(*location)
    rot = unreal.Rotator(pitch=rotation[0], yaw=rotation[1], roll=rotation[2])
    cam = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.CameraActor)
    actor = cam[0] if cam else None
    if actor is None:
        actor = world.spawn_actor(unreal.CameraActor, loc, rot)
        actor.set_actor_label("StadiumVerifyCam")
    actor.set_actor_location(loc, False, True)
    actor.set_actor_rotation(rot, True)
    pc = unreal.GameplayStatics.get_player_controller(world, 0)
    if pc:
        pc.set_view_target_with_blend(actor, 0.0)
    return actor


def shot(world, name):
    folder = os.path.join(unreal.Paths.project_saved_dir(), "StadiumShots")
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, name + ".png")
    try:
        unreal.AutomationLibrary.take_high_res_screenshot(1920, 1080, path)
    except Exception:
        unreal.SystemLibrary.execute_console_command(world, "HighResShot 1920x1080")
    SHOTS.append(path)
    log("shot %s" % path)


def tick(_delta):
    global STEP, STARTED
    world = game_world()
    if world is None:
        return True
    now = time.time()
    if STARTED is None:
        STARTED = now
        log("game world ready night=%s" % NIGHT)
        labels = []
        for actor in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
            labels.append(actor.get_actor_label())
        needed = ("Stadium_Bowl", "Stadium_Roof", "CrowdFill_Bowl", "Stadium_Scoreboard", "LED_0")
        missing = [name for name in needed if name not in labels]
        log("actors %d missing %s" % (len(labels), missing))
        if NIGHT:
            apply_night(world)
        return True
    elapsed = now - STARTED
    # wait for streaming and a few frames, then walk cameras
    index = int((elapsed - 4.0) / 2.5)
    if elapsed < 4.0:
        return True
    if index < len(CAMERAS) and STEP <= index:
        name, loc, rot = CAMERAS[index]
        spawn_camera(world, loc, rot)
        prefix = "night_" if NIGHT else "day_"
        shot(world, prefix + name)
        STEP = index + 1
        return True
    if index >= len(CAMERAS) and elapsed > 4.0 + len(CAMERAS) * 2.5 + 2.0:
        log("VERIFY_DONE shots=%s" % SHOTS)
        unreal.SystemLibrary.execute_console_command(world, "quit")
        return False
    return True


def main():
    global HANDLE
    log("verify start")
    HANDLE = unreal.register_slate_post_tick_callback(tick)


try:
    main()
except Exception:
    log(traceback.format_exc())
    raise
