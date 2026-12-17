"""PIE cue test on L_Match only — no map saves; real match/crowd events only for acceptance."""
import os

import unreal

LOG_PATH = os.path.join(unreal.Paths.project_saved_dir(), "AudioPieMatch.log")
LINES = []
STATE = {"step": "pie", "wait": 0, "handle": None, "fired": set(), "busy": False}


def log(msg):
    text = "AUDIO MATCH " + str(msg)
    LINES.append(text)
    unreal.log(text)
    try:
        with open(LOG_PATH, "w", encoding="utf-8") as handle:
            handle.write("\n".join(LINES) + "\n")
    except OSError:
        pass


def game_world():
    return unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()


def find_directors(world):
    if world is None:
        return []
    return [
        actor for actor in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor) or []
        if actor.get_class().get_name().startswith("BP_AudioDirector")
    ]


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


def cheer_playing(actor):
    for comp in actor.get_components_by_class(unreal.AudioComponent):
        sound = None
        try:
            sound = comp.get_editor_property("sound")
        except Exception:
            pass
        name = sound.get_name() if sound else ""
        try:
            if "CrowdCheer" in name and comp.is_playing():
                return True
        except Exception:
            pass
    return False


def director_flags(actor, label):
    for prop in ("bCrowdMoodBound", "bEventsBound", "bShortWhistlePending"):
        try:
            log("%s %s=%s" % (label, prop, actor.get_editor_property(prop)))
        except Exception as exc:
            log("%s %s unreadable: %s" % (label, prop, exc))


def crowd_managers(play):
    return [
        actor for actor in (unreal.GameplayStatics.get_all_actors_of_class(play, unreal.Actor) or [])
        if "CrowdManager" in actor.get_class().get_name()
    ]


def broadcast_mood(play, label, mood_name):
    managers = crowd_managers(play)
    log("%s crowd managers %d" % (label, len(managers)))
    if not managers:
        log("%s SKIP no SoccerCrowdManager" % label)
        return False
    stand = unreal.Stand.NORTH
    mood = unreal.CrowdMood.CHEER if mood_name == "Cheer" else unreal.CrowdMood.BOO
    try:
        managers[0].on_crowd_mood.broadcast(stand, mood)
        log("%s broadcast OnCrowdMood %s" % (label, mood_name))
        return True
    except Exception as exc:
        log("%s broadcast failed: %s" % (label, exc))
        return False


def try_stat_audio(play):
    try:
        unreal.SystemLibrary.execute_console_command(play, "stat audio")
        log("stat audio toggled")
    except Exception as exc:
        log("stat audio unavailable: %s" % exc)


def finish():
    log("finish")
    if STATE.get("handle"):
        try:
            unreal.unregister_slate_post_tick_callback(STATE["handle"])
        except Exception:
            pass


def on_tick(_delta):
    if STATE["busy"]:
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
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    step = STATE["step"]
    if step == "pie":
        if not les.is_in_play_in_editor():
            les.editor_request_begin_play()
            log("requested PIE")
        STATE["step"] = "wait"
        STATE["wait"] = 0
        return
    if step == "wait":
        STATE["wait"] += 1
        play = game_world()
        found = find_directors(play)
        if STATE["wait"] in (1, 30, 60, 120):
            log("wait %s directors %d" % (STATE["wait"], len(found)))
        if found and STATE["wait"] >= 15:
            STATE["director"] = found[0]
            STATE["play"] = play
            STATE["gs"] = unreal.GameplayStatics.get_game_state(play)
            STATE["started"] = unreal.GameplayStatics.get_time_seconds(play)
            log("PIE ready directors=%d" % len(found))
            component_report(found[0], "start")
            director_flags(found[0], "start")
            try_stat_audio(play)
            STATE["step"] = "cues"
            STATE["wait"] = 0
            return
        if STATE["wait"] > 400:
            log("no director in PIE")
            finish()
        return
    if step == "cues":
        STATE["wait"] += 1
        play = STATE["play"]
        director = STATE["director"]
        gs = STATE["gs"]
        elapsed = unreal.GameplayStatics.get_time_seconds(play) - STATE["started"]
        fired = STATE["fired"]

        def once(key, at, action):
            if key not in fired and elapsed >= at:
                fired.add(key)
                action()

        once("bind2", 2.0, lambda: director_flags(director, "bind_2s"))
        once("bind4", 4.0, lambda: director_flags(director, "bind_4s"))
        once("bind6", 6.0, lambda: director_flags(director, "bind_6s"))
        once("whistle", 8.0, lambda: (
            gs.broadcast_match_event(unreal.MatchEvent.WHISTLE, unreal.Vector(0, 0, 0)),
            log("event Whistle"),
        ))
        once("after_whistle", 8.8, lambda: component_report(director, "after_whistle"))
        once("whistle2", 10.5, lambda: (
            gs.broadcast_match_event(unreal.MatchEvent.WHISTLE, unreal.Vector(0, 0, 0)),
            log("event Whistle repeat"),
        ))
        once("after_whistle2", 11.2, lambda: component_report(director, "after_whistle2"))
        once("hits", 12.0, lambda: (
            gs.broadcast_match_event(unreal.MatchEvent.BIG_HIT, unreal.Vector(400, 0, 0)),
            log("event BigHit"),
        ))
        once("foul", 12.5, lambda: (
            gs.broadcast_match_event(unreal.MatchEvent.FOUL, unreal.Vector(0, 0, 0)),
            log("event Foul"),
        ))
        once("goal", 14.0, lambda: (gs.on_score_changed.broadcast(1, 0), log("score 1-0")))
        once("after_goal", 14.6, lambda: component_report(director, "after_goal"))
        once("half", 16.0, lambda: (
            gs.on_match_phase_changed.broadcast(unreal.MatchPhase.HALF_TIME),
            log("phase HalfTime"),
        ))
        once("after_half", 16.6, lambda: component_report(director, "after_half"))
        once("cheer_early", 14.8, lambda: broadcast_mood(play, "early", "Cheer"))
        once("cheer_late", 18.0, lambda: broadcast_mood(play, "late", "Cheer"))
        once("after_cheer", 18.4, lambda: (
            component_report(director, "after_cheer"),
            director_flags(director, "after_cheer"),
            log("MS_CrowdCheer_playing=%s" % cheer_playing(director)),
        ))
        once("boo_mood", 19.0, lambda: broadcast_mood(play, "boo_mood", "Boo"))
        once("card", 19.5, lambda: (
            gs.broadcast_match_event(unreal.MatchEvent.CARD, unreal.Vector(0, 0, 0)),
            log("event Card"),
        ))
        once("final", 21.0, lambda: (
            component_report(director, "final"),
            director_flags(director, "final"),
            log("montage MS_Kick MS_Pass MS_Fall pending Gokul notifies"),
            log("done"),
            finish(),
        ))


STATE["handle"] = unreal.register_slate_post_tick_callback(on_tick)
log("callback registered")