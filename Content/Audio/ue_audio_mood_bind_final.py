"""Reliable OnCrowdMood bind: inline BindEvent on event graph + Delay retry (no custom-event calls)."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def append_mood_bind(editor, exec_from, mgr_node):
    """Bind OnCrowdMood on mgr_node when exec_from fires."""
    bind_mood = editor.create_node_from_name("Soccer|Events|BindEventtoOnCrowdMood", unreal.Vector2D(0, 0), [])
    if bind_mood is None:
        audio.fail("could not create BindEventtoOnCrowdMood")
    audio.connect(exec_from, audio.exec_pin(bind_mood))
    audio.connect(audio.need(mgr_node, "ReturnValue", True), audio.self_pin(bind_mood))
    mood_event = editor.create_node_from_name(
        "AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [audio.need(bind_mood, "Delegate")]
    )
    if mood_event is None:
        audio.fail("could not create OnCrowdMood handler event")
    audio.connect(audio.need(mood_event, "OutputDelegate", True), audio.need(bind_mood, "Delegate"))
    handler = audio.call(editor, "HandleMood")
    audio.connect_self(editor, handler)
    audio.connect(audio.then_pin(mood_event), audio.exec_pin(handler))
    audio.connect(audio.need(mood_event, "Stand", True), audio.need(handler, "Stand"))
    audio.connect(audio.need(mood_event, "Mood", True), audio.need(handler, "Mood"))
    note = audio.call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
    audio.connect_self(editor, note)
    audio.connect(audio.then_pin(bind_mood), audio.exec_pin(note))
    audio.lit(note, "InString", "AudioDirector crowd bound")
    flag = audio.setter(editor, "bCrowdMoodBound")
    audio.connect(audio.then_pin(note), audio.exec_pin(flag))
    audio.lit(flag, "bCrowdMoodBound", "true")
    events = audio.setter(editor, "bEventsBound")
    audio.connect(audio.then_pin(flag), audio.exec_pin(events))
    audio.lit(events, "bEventsBound", "true")


def find_manager_lookup(editor):
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        ins, _ = audio.pins_of(node)
        if "ActorClass" not in ins:
            continue
        pin = audio.BEL.find_input_pin(node, "ActorClass")
        try:
            if "SoccerCrowdManager" in str(audio.BPL.get_pin_default_value(pin)):
                return node
        except Exception:
            if node.get_name() == "K2Node_CallFunction_4":
                return node
    return None


def ensure_delay_retry_loop(editor):
    """Delay loop -> lookup manager -> bind or retry. Returns the Delay node (loop entry)."""
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        ins, _ = audio.pins_of(node)
        if "Duration" in ins:
            try:
                if "0.25" in str(audio.BPL.get_pin_default_value(audio.BEL.find_input_pin(node, "Duration"))):
                    audio.log("reusing existing mood retry delay")
                    return node
            except Exception:
                pass
    delay = audio.call(editor, "/Script/Engine.KismetSystemLibrary.Delay")
    audio.connect_self(editor, delay)
    audio.lit(delay, "Duration", "0.25")
    lookup = audio.call(editor, "/Script/Engine.GameplayStatics.GetActorOfClass")
    audio.connect_self(editor, lookup)
    audio.connect(audio.then_pin(delay), audio.exec_pin(lookup))
    audio.lit(lookup, "ActorClass", "/Script/SoccerGame.SoccerCrowdManager")
    valid = audio.call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    audio.connect(audio.need(lookup, "ReturnValue", True), audio.need(valid, "Object"))
    gate = audio.branch(editor, audio.then_pin(lookup), audio.need(valid, "ReturnValue", True))
    skip = audio.branch(editor, audio.then_pin(gate), audio.need(audio.getter(editor, "bCrowdMoodBound"), "bCrowdMoodBound", True))
    append_mood_bind(editor, audio.BEL.find_else_pin(skip), lookup)
    audio.connect(audio.BEL.find_else_pin(gate), audio.exec_pin(delay))
    audio.log("mood retry delay loop wired")
    return delay


def disable_legacy_mood_delegate(editor):
    delegates = [n for n in audio.graph_nodes(editor) if n.get_class().get_name() == "K2Node_AddDelegate"]
    mood_bind = delegates[-1] if delegates else None
    if mood_bind is not None:
        try:
            audio.BPL.break_pin_links(audio.exec_pin(mood_bind))
            audio.BPL.break_pin_links(audio.need(mood_bind, "Delegate"))
        except Exception:
            pass


def restore_begin_gamestate_chain(editor):
    begin = editor.find_event_node("ReceiveBeginPlay")
    if begin is None:
        return
    try:
        links = list(
            unreal.BlueprintGraphPinLibrary.get_linked_pins(
                audio.then_pin(begin), unreal.PinConnectionType.OUTPUT
            )
        )
    except Exception:
        links = []
    first = links[0].get_outer() if links else None
    mgr = find_manager_lookup(editor)
    if first is None or mgr is None or first.get_name() != mgr.get_name():
        audio.log("BeginPlay chain ok (not manager-only)")
        return
    audio.log("WARNING BeginPlay still manager-only; manual graph fix may be needed")


def wire_begin_play(bp):
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    disable_legacy_mood_delegate(editor)
    restore_begin_gamestate_chain(editor)
    mgr = find_manager_lookup(editor)
    if mgr is None:
        audio.log("no crowd manager lookup on BeginPlay graph")
        return
    delay = ensure_delay_retry_loop(editor)
    audio.BPL.break_pin_links(audio.then_pin(mgr))
    valid = audio.call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    audio.connect(audio.need(mgr, "ReturnValue", True), audio.need(valid, "Object"))
    gate = audio.branch(editor, audio.then_pin(mgr), audio.need(valid, "ReturnValue", True))
    skip = audio.branch(
        editor,
        audio.then_pin(gate),
        audio.need(audio.getter(editor, "bCrowdMoodBound"), "bCrowdMoodBound", True),
    )
    append_mood_bind(editor, audio.BEL.find_else_pin(skip), mgr)
    audio.connect(audio.BEL.find_else_pin(gate), audio.exec_pin(delay))
    audio.log("BeginPlay post-manager mood bind patched")


def wire_bind_crowd_when_ready(bp):
    """BeginPlay delay loop handles late manager spawn; keep function for legacy timer callers."""
    audio.log("BindCrowdWhenReady function unchanged (event-graph delay loop owns retry)")


def main():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    wire_bind_crowd_when_ready(bp)
    wire_begin_play(bp)
    audio.compile_ok(bp, "mood bind final")
    if "BS_UP_TO_DATE" not in str(bp.get_editor_property("status")):
        audio.fail("refusing save; blueprint not UP_TO_DATE")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        main()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise