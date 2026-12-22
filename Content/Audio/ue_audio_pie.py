"""Place one BP_AudioDirector in L_Match_Art, then play the cues in PIE.

Full editor only. The commandlet starts with audio disabled.
"""
import os
import stat

import unreal

PROJECT = os.path.normpath(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
MAP_FILE = os.path.join(PROJECT, "Content", "Maps", "L_Match_Art.umap")
LOG_PATH = os.path.join(unreal.Paths.project_saved_dir(), "AudioPie.log")
SENTINEL = LOG_PATH + ".running"
LINES = []

ALREADY_RUNNING = os.path.exists(SENTINEL)
if not ALREADY_RUNNING:
    with open(SENTINEL, "w", encoding="utf-8") as handle:
        handle.write("running\n")

if not ALREADY_RUNNING:
    STATE = {"step": "prepare", "wait": 0, "handle": None, "busy": False}


def log(msg):
    text = "AUDIO PIE " + str(msg)
    LINES.append(text)
    unreal.log(text)
    try:
        with open(LOG_PATH, "w", encoding="utf-8") as handle:
            handle.write("\n".join(LINES) + "\n")
    except OSError:
        pass


def editor_world():
    return unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()


def game_world():
    return unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()


def director_class():
    return unreal.EditorAssetLibrary.load_blueprint_class("/Game/Audio/BP_AudioDirector")


def find_directors(world):
    found = []
    if world is None:
        return found
    for actor in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor) or []:
        if actor.get_class().get_name().startswith("BP_AudioDirector"):
            found.append(actor)
    return found


def end_play():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    try:
        if les.is_in_play_in_editor():
            les.editor_request_end_play()
            log("requested end play")
    except Exception as exc:
        log("end play failed: %s" % exc)


def make_writable(path):
    if os.path.isfile(path):
        os.chmod(path, stat.S_IWRITE | stat.S_IREAD)
        log("writable %s" % path)


def verify_assets():
    classes = (
        ("/Game/Audio/Mix/SC_Master", 1.0, None),
        ("/Game/Audio/Mix/SC_SFX", 0.82, "SC_Master"),
        ("/Game/Audio/Mix/SC_Crowd", 0.48, "SC_Master"),
    )
    for path, expected, parent_name in classes:
        asset = unreal.load_asset(path)
        if not asset:
            log("missing %s" % path)
            continue
        volume = asset.get_editor_property("properties").get_editor_property("volume")
        parent = asset.get_editor_property("parent_class")
        log("class %s volume %.2f parent %s" % (
            asset.get_name(), volume, parent.get_name() if parent else "none"))
    for path in ("/Game/Audio/Mix/SM_WhistleDuckShort", "/Game/Audio/Mix/SM_WhistleDuckLong"):
        mix = unreal.load_asset(path)
        if not mix:
            log("missing %s" % path)
            continue
        log("mix %s duration %.2f" % (mix.get_name(), mix.get_editor_property("duration")))
    for name in (
        "MS_Kick", "MS_Pass", "MS_Whistle_Short", "MS_Whistle_Long", "MS_BodyHit",
        "MS_Fall", "MS_CrowdBed", "MS_CrowdCheer", "MS_CrowdBoo", "MS_CrowdGoalRoar",
    ):
        asset = unreal.load_asset("/Game/Audio/MetaSounds/" + name)
        log("source %s class %s" % (name, asset.get_class().get_name() if asset else "MISSING"))
    for name in ("AN_MS_Kick", "AN_MS_Pass", "AN_MS_Fall"):
        asset = unreal.load_asset("/Game/Audio/Notifies/" + name)
        if asset is None:
            log("notify %s MISSING" % name)
            continue
        unreal.BlueprintEditorLibrary.compile_blueprint(asset)
        log("notify %s compiled" % name)


def set_score_baseline():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo = unreal.get_default_object(bp.generated_class())
    for name in ("LastCats", "LastDucks"):
        cdo.set_editor_property(name, 0)
        log("default %s = %s" % (name, cdo.get_editor_property(name)))
    log("saved blueprint %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


def save_art():
    world = editor_world()
    package = world.get_outermost() if world else None
    log("saving package %s" % (package.get_name() if package else None))
    try:
        saved = unreal.EditorLoadingAndSavingUtils.save_packages([package], False)
        log("save_packages %s" % saved)
        return bool(saved)
    except Exception as exc:
        log("save_packages failed: %s" % exc)
    try:
        saved = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).save_current_level()
        log("save_current_level %s" % saved)
        return bool(saved)
    except Exception as exc:
        log("save_current_level failed: %s" % exc)
        return False


def director_flags(actor, label):
    for prop in ("bCrowdMoodBound", "bEventsBound", "bShortWhistlePending"):
        try:
            log("%s %s=%s" % (label, prop, actor.get_editor_property(prop)))
        except Exception as exc:
            log("%s %s unreadable: %s" % (label, prop, exc))


def attenuation_report(actor, label):
    for comp in actor.get_components_by_class(unreal.AudioComponent):
        settings = None
        try:
            settings = comp.get_editor_property("attenuation_settings")
        except Exception:
            pass
        interior = None
        falloff = None
        if settings:
            try:
                falloff = settings.get_editor_property("falloff_distance")
            except Exception:
                pass
            try:
                interior = settings.get_editor_property("attenuation_shape_extents")
            except Exception:
                pass
        log(
            "%s %s attenuation=%s falloff=%s extents=%s"
            % (label, comp.get_name(), settings.get_name() if settings else None, falloff, interior)
        )


def component_report(actor, label):
    for comp in actor.get_components_by_class(unreal.AudioComponent):
        sound = None
        try:
            sound = comp.get_editor_property("sound")
        except Exception:
            pass
        try:
            playing = comp.is_playing()
        except Exception as exc:
            playing = exc
        log("%s %s playing=%s sound=%s" % (label, comp.get_name(), playing, sound.get_name() if sound else None))


def call_director(director, name, *args):
    try:
        if args:
            director.call_method(name, args if len(args) > 1 else (args[0],))
        else:
            director.call_method(name)
        log("called %s" % name)
        return True
    except Exception as exc:
        log("call %s failed: %s" % (name, exc))
        return False


def on_tick(_delta):
    if STATE.get("busy"):
        return
    STATE["busy"] = True
    try:
        tick_body()
    except Exception as exc:
        log("tick error: %s" % exc)
        finish()
    finally:
        STATE["busy"] = False


def tick_body():
    step = STATE["step"]
    world = editor_world()
    path = world.get_path_name() if world else ""
    if step == "prepare":
        les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
        if les.is_in_play_in_editor():
            play = game_world()
            found = find_directors(play)
            if found:
                STATE["director"] = found[0]
                STATE["play"] = play
                STATE["gs"] = unreal.GameplayStatics.get_game_state(play)
                STATE["step"] = "cues"
                STATE["started"] = unreal.GameplayStatics.get_time_seconds(play)
                STATE["fired"] = set()
                log("joined running PIE with %d director(s)" % len(found))
                component_report(found[0], "join")
                return
        end_play()
        STATE["step"] = "after_end_play"
        STATE["wait"] = 0
        return
    if step == "after_end_play":
        les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
        STATE["wait"] += 1
        if les.is_in_play_in_editor():
            if STATE["wait"] % 10 == 1:
                try:
                    les.editor_request_end_play()
                except Exception:
                    pass
            if STATE["wait"] < 60:
                return
        make_writable(MAP_FILE)
        verify_assets()
        set_score_baseline()
        STATE["step"] = "load_art"
        return
    if step == "load_art":
        if "L_Match_Art" in path and "L_Match_Art.L_Match_Art" in path:
            log("editor world %s" % path)
            STATE["step"] = "place"
            return
        log("loading L_Match_Art from %s" % path)
        unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level("/Game/Maps/L_Match_Art")
        STATE["step"] = "wait_art"
        STATE["wait"] = 0
        return
    if step == "wait_art":
        STATE["wait"] += 1
        if "L_Match_Art.L_Match_Art" in path:
            STATE["step"] = "place"
        elif STATE["wait"] > 200:
            log("L_Match_Art did not load")
            finish()
        return
    if step == "place":
        existing = find_directors(world)
        log("directors in art level: %d" % len(existing))
        changed = False
        if len(existing) > 1:
            for extra in existing[1:]:
                extra.destroy_actor()
            existing = existing[:1]
            changed = True
        if not existing:
            spawned = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_class(
                director_class(), unreal.Vector(0.0, 0.0, 200.0), unreal.Rotator(0.0, 0.0, 0.0)
            )
            log("spawned %s" % (spawned.get_path_name() if spawned else None))
            changed = True
        if not changed:
            log("one director already placed; map left unchanged")
            STATE["step"] = "load_match"
            STATE["wait"] = 0
            return
        if save_art():
            STATE["step"] = "load_match"
            STATE["wait"] = 0
        else:
            log("map save failed; placement is not stored")
            finish()
        return
    if step == "load_match":
        STATE["wait"] += 1
        if STATE["wait"] < 20:
            return
        log("loading L_Match")
        unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level("/Game/Maps/L_Match")
        STATE["step"] = "wait_match"
        STATE["wait"] = 0
        return
    if step == "wait_match":
        STATE["wait"] += 1
        if path.endswith("L_Match.L_Match"):
            log("editor world %s" % path)
            STATE["step"] = "pie"
        elif STATE["wait"] > 200:
            log("L_Match did not load")
            finish()
        return
    if step == "pie":
        les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
        if not les.is_in_play_in_editor():
            les.editor_request_begin_play()
            log("requested PIE")
        STATE["step"] = "wait_pie"
        STATE["wait"] = 0
        return
    if step == "wait_pie":
        STATE["wait"] += 1
        play_world = game_world()
        found = find_directors(play_world)
        if STATE["wait"] in (1, 30, 90, 180):
            log("pie wait %s world %s directors %d" % (
                STATE["wait"], play_world.get_path_name() if play_world else None, len(found)))
        if found:
            STATE["director"] = found[0]
            STATE["play"] = play_world
            log("PIE has %d director(s)" % len(found))
            component_report(found[0], "start")
            director_flags(found[0], "start")
            attenuation_report(found[0], "start")
            gs = unreal.GameplayStatics.get_game_state(play_world)
            STATE["gs"] = gs
            log("game state %s" % (gs.get_class().get_name() if gs else None))
            STATE["step"] = "cues"
            STATE["wait"] = 0
            STATE["started"] = unreal.GameplayStatics.get_time_seconds(play_world)
            STATE["fired"] = set()
            return
        if STATE["wait"] > 400:
            log("director was not in the PIE world")
            finish()
        return
    if step == "cues":
        STATE["wait"] += 1
        play = STATE.get("play")
        elapsed = unreal.GameplayStatics.get_time_seconds(play) - STATE["started"] if play else 0.0
        gs = STATE.get("gs")
        director = STATE["director"]
        fired = STATE["fired"]

        def once(key, at, action):
            if key not in fired and elapsed >= at:
                fired.add(key)
                action()

        def snapshot(label):
            component_report(director, label)

        once("whistle", 1.0, lambda: (
            gs.broadcast_match_event(unreal.MatchEvent.WHISTLE, unreal.Vector(0, 0, 0)),
            log("event Whistle"),
        ))
        once("after_whistle", 1.6, lambda: (
            snapshot("after_whistle"),
            director_flags(director, "after_whistle"),
            report_sound_mix("after_whistle"),
        ))
        once("bind_wait", 3.0, lambda: director_flags(director, "bind_wait"))
        once("hits", 3.0, lambda: (
            gs.broadcast_match_event(unreal.MatchEvent.BIG_HIT, unreal.Vector(400, 0, 0)),
            log("event BigHit"),
            gs.broadcast_match_event(unreal.MatchEvent.FOUL, unreal.Vector(0, 0, 0)),
            log("event Foul"),
        ))
        once("after_hits", 3.5, lambda: snapshot("after_hits"))
        once("goal", 5.0, lambda: (
            gs.on_score_changed.broadcast(1, 0),
            log("score 1-0"),
        ))
        once("after_goal", 5.6, lambda: snapshot("after_goal"))
        once("repeat", 7.0, lambda: (
            gs.on_score_changed.broadcast(1, 0),
            log("score 1-0 repeated"),
            gs.on_match_phase_changed.broadcast(unreal.MatchPhase.HALF_TIME),
            log("phase HalfTime"),
        ))
        once("after_half", 7.6, lambda: snapshot("after_half"))
        once("functions", 9.0, lambda: (
            log("montage notifies are not on the montages; calling PlayKick PlayPass PlayFall directly"),
            call_director(director, "PlayKick", unreal.Vector(120.0, 0.0, 0.0)),
            call_director(director, "PlayPass", unreal.Vector(-120.0, 0.0, 0.0)),
            call_director(director, "PlayFall", unreal.Vector(0.0, 120.0, 0.0)),
        ))
        once("overlap", 9.4, lambda: snapshot("overlap"))
        def broadcast_mood(label, mood_name):
            managers = [
                actor for actor in (unreal.GameplayStatics.get_all_actors_of_class(play, unreal.Actor) or [])
                if "CrowdManager" in actor.get_class().get_name()
            ]
            log("%s crowd managers %d" % (label, len(managers)))
            stand = unreal.Stand.NORTH
            mood = unreal.CrowdMood.CHEER if mood_name == "Cheer" else unreal.CrowdMood.BOO
            if not managers:
                call_director(director, "HandleMood", stand, mood)
                return
            try:
                managers[0].on_crowd_mood.broadcast(stand, mood)
                log("%s broadcast OnCrowdMood %s" % (label, mood_name))
            except Exception as exc:
                log("%s broadcast failed: %s" % (label, exc))
                call_director(director, "HandleMood", stand, mood)

        def report_sound_mix(label):
            for path in ("/Game/Audio/Mix/SM_WhistleDuckShort", "/Game/Audio/Mix/SM_WhistleDuckLong"):
                mix = unreal.load_asset(path)
                if mix:
                    log("%s mix %s duration %.2f" % (label, mix.get_name(), mix.get_editor_property("duration")))

        once("cheer_early", 6.2, lambda: broadcast_mood("early", "Cheer"))
        once("after_early_cheer", 6.6, lambda: snapshot("suppressed_cheer"))
        once("cheer", 12.0, lambda: broadcast_mood("late", "Cheer"))
        once("boo_mood", 12.8, lambda: broadcast_mood("boo", "Boo"))
        once("after_cheer", 12.5, lambda: (
            snapshot("after_cheer"),
            director_flags(director, "after_cheer"),
        ))
        once("duck_restore", 16.0, lambda: (
            snapshot("duck_restore"),
            report_sound_mix("duck_restore"),
        ))
        once("final", 14.0, lambda: (
            snapshot("final"),
            log("done"),
            finish(),
        ))


def finish():
    if STATE.get("finished"):
        return
    STATE["finished"] = True
    log("finish")
    if STATE.get("handle") is not None:
        try:
            unreal.unregister_slate_post_tick_callback(STATE["handle"])
        except Exception:
            pass
    try:
        os.remove(SENTINEL)
    except OSError:
        pass


if not ALREADY_RUNNING:
    STATE["handle"] = unreal.register_slate_post_tick_callback(on_tick)
    log("callback registered")
