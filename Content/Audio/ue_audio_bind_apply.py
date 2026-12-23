"""Bind OnCrowdMood inside a real function graph (not a custom-event call)."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def ensure_apply(bp):
    if audio.BEL.find_graph(bp, "ApplyCrowdMoodBind") is not None:
        audio.log("ApplyCrowdMoodBind already exists")
        return
    editor = audio.fn(bp, "ApplyCrowdMoodBind")
    entry = audio.entry_of(editor)
    manager = audio.call(editor, "/Script/Engine.GameplayStatics.GetActorOfClass")
    audio.connect_self(editor, manager)
    audio.connect(audio.then_pin(entry), audio.exec_pin(manager))
    audio.lit(manager, "ActorClass", "/Script/SoccerGame.SoccerCrowdManager")
    valid = audio.call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    audio.connect(audio.need(manager, "ReturnValue", True), audio.need(valid, "Object"))
    gate = audio.branch(editor, audio.then_pin(manager), audio.need(valid, "ReturnValue", True))
    bind_mood = editor.create_node_from_name("Soccer|Events|BindEventtoOnCrowdMood", unreal.Vector2D(0, 0), [])
    if bind_mood is None:
        audio.fail("ApplyCrowdMoodBind could not bind OnCrowdMood")
    audio.connect(audio.then_pin(gate), audio.exec_pin(bind_mood))
    audio.connect(audio.need(manager, "ReturnValue", True), audio.self_pin(bind_mood))
    mood_event = editor.create_node_from_name(
        "AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [audio.need(bind_mood, "Delegate")]
    )
    if mood_event is None:
        audio.fail("ApplyCrowdMoodBind could not create the mood handler")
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
    bound = audio.setter(editor, "bEventsBound")
    audio.connect(audio.then_pin(flag), audio.exec_pin(bound))
    audio.lit(bound, "bEventsBound", "true")
    done = audio.call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
    audio.connect_self(editor, done)
    audio.connect(audio.then_pin(bound), audio.exec_pin(done))
    audio.lit(done, "InString", "AudioDirector bound")
    audio.log("created ApplyCrowdMoodBind")


def wire_retry(bp):
    retry = audio.fn(bp, "BindCrowdWhenReady")
    ready_gate = None
    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() == "K2Node_IfThenElse":
            ready_gate = node
    if ready_gate is None:
        audio.fail("BindCrowdWhenReady has no branch")
    apply_call = retry.add_call_function_node(
        "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:ApplyCrowdMoodBind"
    ) or retry.add_call_function_node("ApplyCrowdMoodBind")
    if apply_call is None:
        audio.fail("retry could not call ApplyCrowdMoodBind")
    audio.connect_self(retry, apply_call)
    audio.BPL.break_pin_links(audio.then_pin(ready_gate))
    audio.connect(audio.then_pin(ready_gate), audio.exec_pin(apply_call))
    audio.log("BindCrowdWhenReady calls ApplyCrowdMoodBind")


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    ensure_apply(bp)
    wire_retry(bp)
    audio.compile_ok(bp, "apply crowd bind")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        patch()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise