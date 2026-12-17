"""Bind OnCrowdMood once the crowd manager exists.

The art sublevel can start before GameMode spawns SoccerCrowdManager.
BeginPlay binds immediately when the manager is already there, and otherwise
retries for a limited time. A flag stops a second bind.
"""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def pins(node):
    return audio.pins_of(node)


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    if audio.BEL.find_graph(bp, "BindCrowdWhenReady") is not None:
        audio.log("BindCrowdWhenReady already present; leaving the blueprint unchanged")
        audio.compile_ok(bp, "existing crowd bind")
        return

    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    editor.add_member_variable("bCrowdMoodBound", audio.basic("bool"), "false")
    editor.add_member_variable("CrowdBindAttempts", audio.basic("int"), "0")

    getter = None
    delegates = []
    for node in audio.graph_nodes(editor):
        kind = node.get_class().get_name()
        ins, _outs = pins(node)
        if kind == "K2Node_CallFunction" and "ActorClass" in ins:
            getter = node
        if kind == "K2Node_AddDelegate":
            delegates.append(node)
    if getter is None or len(delegates) < 1:
        audio.fail("crowd lookup or mood bind was not found")
    mood_bind = delegates[-1]

    event = editor.create_node_from_name("AddEvent|AddCustomEvent...", unreal.Vector2D(2800, 900), [])
    if event is None:
        audio.fail("could not add DoBindCrowd")
    event_name = "DoBindCrowd"
    try:
        event.set_editor_property("CustomFunctionName", event_name)
        audio.log("named custom event %s" % event_name)
    except Exception as exc:
        audio.log("custom event rename failed: %s" % exc)
        try:
            event_name = str(event.get_editor_property("CustomFunctionName"))
        except Exception as read_exc:
            audio.log("custom event name unreadable: %s" % read_exc)
            event_name = event.get_name()
        audio.log("using event name %s" % event_name)

    manager = audio.call(editor, "/Script/Engine.GameplayStatics.GetActorOfClass")
    audio.connect_self(editor, manager)
    audio.connect(audio.then_pin(event), audio.exec_pin(manager))
    audio.lit(manager, "ActorClass", "/Script/SoccerGame.SoccerCrowdManager")
    late_bind = editor.create_node_from_name("Soccer|Events|BindEventtoOnCrowdMood", unreal.Vector2D(0, 0), [])
    if late_bind is None:
        audio.fail("DoBindCrowd could not bind OnCrowdMood")
    audio.connect(audio.then_pin(manager), audio.exec_pin(late_bind))
    audio.connect(audio.need(manager, "ReturnValue", True), audio.self_pin(late_bind))
    mood_event = editor.create_node_from_name(
        "AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [audio.need(late_bind, "Delegate")]
    )
    if mood_event is None:
        audio.fail("DoBindCrowd could not create the mood handler")
    audio.connect(audio.need(mood_event, "OutputDelegate", True), audio.need(late_bind, "Delegate"))
    handler = audio.call(editor, "HandleMood")
    audio.connect_self(editor, handler)
    audio.connect(audio.then_pin(mood_event), audio.exec_pin(handler))
    audio.connect(audio.need(mood_event, "Stand", True), audio.need(handler, "Stand"))
    audio.connect(audio.need(mood_event, "Mood", True), audio.need(handler, "Mood"))
    note = audio.call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
    audio.connect_self(editor, note)
    audio.connect(audio.then_pin(late_bind), audio.exec_pin(note))
    audio.lit(note, "InString", "AudioDirector crowd bound")

    retry = audio.fn(bp, "BindCrowdWhenReady")
    entry = audio.entry_of(retry)
    already = audio.branch(
        retry,
        audio.then_pin(entry),
        audio.need(audio.getter(retry, "bCrowdMoodBound"), "bCrowdMoodBound", True),
    )
    plus = audio.call(retry, "/Script/Engine.KismetMathLibrary.Add_IntInt")
    audio.connect(audio.need(audio.getter(retry, "CrowdBindAttempts"), "CrowdBindAttempts", True), audio.need(plus, "A"))
    audio.lit(plus, "B", "1")
    store_attempts = audio.setter(retry, "CrowdBindAttempts")
    audio.connect(audio.BEL.find_else_pin(already), audio.exec_pin(store_attempts))
    audio.connect(audio.need(plus, "ReturnValue", True), audio.need(store_attempts, "CrowdBindAttempts"))
    too_many = audio.call(retry, "/Script/Engine.KismetMathLibrary.Greater_IntInt")
    audio.connect(audio.need(plus, "ReturnValue", True), audio.need(too_many, "A"))
    audio.lit(too_many, "B", "40")
    stop = audio.branch(retry, audio.then_pin(store_attempts), audio.need(too_many, "ReturnValue", True))
    lookup = audio.call(retry, "/Script/Engine.GameplayStatics.GetActorOfClass")
    audio.connect_self(retry, lookup)
    audio.connect(audio.BEL.find_else_pin(stop), audio.exec_pin(lookup))
    audio.lit(lookup, "ActorClass", "/Script/SoccerGame.SoccerCrowdManager")
    ready = audio.call(retry, "/Script/Engine.KismetSystemLibrary.IsValid")
    audio.connect(audio.need(lookup, "ReturnValue", True), audio.need(ready, "Object"))
    ready_gate = audio.branch(retry, audio.then_pin(lookup), audio.need(ready, "ReturnValue", True))
    again = audio.call(retry, "/Script/Engine.KismetSystemLibrary.K2_SetTimer")
    audio.connect_self(retry, again)
    audio.connect(audio.BEL.find_else_pin(ready_gate), audio.exec_pin(again))
    audio.lit(again, "FunctionName", "BindCrowdWhenReady")
    audio.lit(again, "Time", "0.25")
    audio.lit(again, "bLooping", "false")
    mark = audio.setter(retry, "bCrowdMoodBound")
    audio.connect(audio.then_pin(ready_gate), audio.exec_pin(mark))
    audio.lit(mark, "bCrowdMoodBound", "true")
    call_bind = None
    for path in (
        event_name,
        "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:%s" % event_name,
    ):
        call_bind = retry.add_call_function_node(path)
        if call_bind:
            audio.log("retry calls %s" % path)
            break
    if call_bind is None:
        audio.fail("BindCrowdWhenReady could not call %s" % event_name)
    audio.connect_self(retry, call_bind)
    audio.connect(audio.then_pin(mark), audio.exec_pin(call_bind))

    audio.BPL.break_pin_links(audio.then_pin(getter))
    valid = audio.call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    audio.connect(audio.need(getter, "ReturnValue", True), audio.need(valid, "Object"))
    gate = audio.branch(editor, audio.then_pin(getter), audio.need(valid, "ReturnValue", True))
    mark_now = audio.setter(editor, "bCrowdMoodBound")
    audio.connect(audio.then_pin(gate), audio.exec_pin(mark_now))
    audio.lit(mark_now, "bCrowdMoodBound", "true")
    audio.connect(audio.then_pin(mark_now), audio.exec_pin(mood_bind))
    start_retry = None
    for path in (
        "BindCrowdWhenReady",
        "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:BindCrowdWhenReady",
    ):
        start_retry = editor.add_call_function_node(path)
        if start_retry:
            break
    if start_retry is None:
        audio.fail("BeginPlay could not call BindCrowdWhenReady")
    audio.connect_self(editor, start_retry)
    audio.connect(audio.BEL.find_else_pin(gate), audio.exec_pin(start_retry))
    audio.log("BeginPlay retries the crowd bind when the manager is missing")

    audio.compile_ok(bp, "crowd bind retry")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        patch()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise
