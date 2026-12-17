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
        volume = None
        try:
            sound = comp.get_editor_property("sound")
        except Exception:
            pass
        try:
            volume = comp.get_editor_property("volume_multiplier")
        except Exception:
            pass
        try:
            playing = comp.is_playing()
        except Exception as exc:
            playing = exc
        log(
            "%s %s playing=%s vol=%s sound=%s"
            % (label, comp.get_name(), playing, volume, sound.get_name() if sound else None)
        )


def sound_playing(actor, token):
    for comp in actor.get_components_by_class(unreal.AudioComponent):
        sound = None
        try:
            sound = comp.get_editor_property("sound")
        except Exception:
            pass
        name = sound.get_name() if sound else ""
        try:
            if token in name and comp.is_playing():
                return True
        except Exception:
            pass
    return False


def cheer_playing(actor):
    return sound_playing(actor, "CrowdCheer")


def boo_playing(actor):
    return sound_playing(actor, "CrowdBoo")


def whistle_short_playing(actor):
    return sound_playing(actor, "Whistle_Short")


def whistle_long_playing(actor):
    return sound_playing(actor, "Whistle_Long")


def crowd_bed_volume(actor):
    for comp in actor.get_components_by_class(unreal.AudioComponent):
        if "Bed" not in comp.get_name():
            continue
        try:
            return comp.get_editor_property("volume_multiplier")
        except Exception:
            pass
    return None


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


def mix_asset_report(label):
    for path in ("/Game/Audio/Mix/SM_WhistleDuckShort", "/Game/Audio/Mix/SM_WhistleDuckLong"):
        mix = unreal.load_asset(path)
        if mix:
            log(
                "%s mix %s duration %.2f crowd_adj %.2f"
                % (
                    label,
                    mix.get_name(),
                    mix.get_editor_property("duration"),
                    mix.get_editor_property("sound_class_effects")[0].get_editor_property("volume_adjuster"),
                )
            )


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
        if STATE["wait"] in (1, 5, 15, 30, 60):
            log("wait %s directors %d" % (STATE["wait"], len(found)))
        if found and STATE["wait"] >= 2:
            STATE["director"] = found[0]
            STATE["play"] = play
            STATE["gs"] = unreal.GameplayStatics.get_game_state(play)
            STATE["started"] = unreal.GameplayStatics.get_time_seconds(play)
            log("PIE ready directors=%d" % len(found))
            if len(found) != 1:
                log("WARN expected exactly 1 director at runtime")
            log("crowd_managers_at_start=%d" % len(crowd_managers(play)))
            log("crowd_bed_vol_start=%s" % crowd_bed_volume(found[0]))
            component_report(found[0], "start")
            director_flags(found[0], "start")
            mix_asset_report("start")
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

        once("bind1", 0.5, lambda: director_flags(director, "bind_0p5s"))
        once("bind2", 2.0, lambda: director_flags(director, "bind_2s"))
        once("whistle1", 2.5, lambda: (
            gs.broadcast_match_event(unreal.MatchEvent.WHISTLE, unreal.Vector(0, 0, 0)),
            log("event Whistle short-path"),
        ))
        once("duck1", 3.0, lambda: (
            log("crowd_bed_vol_during_short_whistle=%s" % crowd_bed_volume(director)),
            component_report(director, "during_short_whistle"),
            director_flags(director, "during_short_whistle"),
            log("MS_Whistle_Short_playing=%s" % whistle_short_playing(director)),
        ))
        once("duck_restore1", 4.2, lambda: (
            log("crowd_bed_vol_after_short_whistle=%s" % crowd_bed_volume(director)),
            component_report(director, "after_short_whistle"),
        ))
        once("cheer", 4.8, lambda: broadcast_mood(play, "cheer", "Cheer"))
        once("after_cheer", 5.3, lambda: (
            component_report(director, "after_cheer"),
            director_flags(director, "after_cheer"),
            log("MS_CrowdCheer_playing=%s" % cheer_playing(director)),
        ))
        once("foul", 6.0, lambda: (
            gs.broadcast_match_event(unreal.MatchEvent.FOUL, unreal.Vector(0, 3350, 0)),
            log("event Foul"),
        ))
        once("after_foul", 6.5, lambda: (
            component_report(director, "after_foul"),
            log("MS_CrowdBoo_playing=%s" % boo_playing(director)),
        ))
        once("card", 7.0, lambda: (
            gs.broadcast_match_event(unreal.MatchEvent.CARD, unreal.Vector(0, 0, 0)),
            log("event Card overlap test"),
        ))
        once("after_card", 7.4, lambda: (
            component_report(director, "after_card"),
            log("MS_CrowdBoo_after_card=%s" % boo_playing(director)),
        ))
        once("boo_mood", 7.8, lambda: broadcast_mood(play, "boo_mood", "Boo"))
        once("after_boo_mood", 8.2, lambda: (
            component_report(director, "after_boo_mood"),
            log("MS_CrowdBoo_mood_only=%s" % boo_playing(director)),
        ))
        once("half", 8.8, lambda: (
            gs.on_match_phase_changed.broadcast(unreal.MatchPhase.HALF_TIME),
            log("phase HalfTime long whistle path"),
        ))
        once("long_whistle", 9.3, lambda: (
            component_report(director, "during_long_whistle"),
            director_flags(director, "during_long_whistle"),
            log("MS_Whistle_Long_playing=%s" % whistle_long_playing(director)),
            log("crowd_bed_vol_during_long_whistle=%s" % crowd_bed_volume(director)),
        ))
        once("long_restore", 11.5, lambda: (
            log("crowd_bed_vol_after_long_whistle=%s" % crowd_bed_volume(director)),
            component_report(director, "after_long_whistle"),
            mix_asset_report("final"),
        ))
        once("goal", 12.0, lambda: (gs.on_score_changed.broadcast(1, 0), log("score 1-0")))
        once("final", 13.0, lambda: (
            component_report(director, "final"),
            director_flags(director, "final"),
            log("montage MS_Kick MS_Pass MS_Fall pending Gokul notifies"),
            log("clipping=NOT_MEASURED stat_audio_only_no_peak_meter"),
            log("done"),
            finish(),
        ))


STATE["handle"] = unreal.register_slate_post_tick_callback(on_tick)
log("callback registered")