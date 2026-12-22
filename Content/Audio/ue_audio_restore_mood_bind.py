"""Remove broken nodes; restore BeginPlay gate + clean CustomEvent_4 late bind."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def recreate_late_bind(editor):
    event = editor.create_node_from_name("AddEvent|AddCustomEvent...", unreal.Vector2D(3200, 900), [])
    if event is None:
        audio.fail("could not create CustomEvent_4")
    try:
        event.set_editor_property("CustomFunctionName", "CustomEvent_4")
    except Exception:
        pass
    manager = audio.call(editor, "/Script/Engine.GameplayStatics.GetActorOfClass")
    audio.connect_self(editor, manager)
    audio.connect(audio.then_pin(event), audio.exec_pin(manager))
    audio.lit(manager, "ActorClass", "/Script/SoccerGame.SoccerCrowdManager")
    late_bind = editor.create_node_from_name("Soccer|Events|BindEventtoOnCrowdMood", unreal.Vector2D(0, 0), [])
    if late_bind is None:
        audio.fail("late bind node missing")
    audio.connect(audio.then_pin(manager), audio.exec_pin(late_bind))
    audio.connect(audio.need(manager, "ReturnValue", True), audio.self_pin(late_bind))
    mood_event = editor.create_node_from_name(
        "AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [audio.need(late_bind, "Delegate")]
    )
    if mood_event is None:
        audio.fail("late mood handler missing")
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
    flag = audio.setter(editor, "bCrowdMoodBound")
    audio.connect(audio.then_pin(note), audio.exec_pin(flag))
    audio.lit(flag, "bCrowdMoodBound", "true")
    events = audio.setter(editor, "bEventsBound")
    audio.connect(audio.then_pin(flag), audio.exec_pin(events))
    audio.lit(events, "bEventsBound", "true")
    done = audio.call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
    audio.connect_self(editor, done)
    audio.connect(audio.then_pin(events), audio.exec_pin(done))
    audio.lit(done, "InString", "AudioDirector bound")
    return event


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    kill = [
        n for n in audio.graph_nodes(editor)
        if n.get_name()
        in {
            "K2Node_CustomEvent_4", "K2Node_CustomEvent_5", "K2Node_CustomEvent_6",
            "K2Node_CallFunction_7", "K2Node_AddDelegate_4",
            "K2Node_IfThenElse_0", "K2Node_IfThenElse_1", "K2Node_IfThenElse_2",
            "K2Node_VariableSet_2", "K2Node_VariableSet_3",
            "K2Node_CallFunction_11", "K2Node_CallFunction_12", "K2Node_CallFunction_14",
            "K2Node_CallFunction_16", "K2Node_CallFunction_17",
            "K2Node_CallFunction_22", "K2Node_CallFunction_23",
        }
    ]
    if kill:
        editor.remove_nodes(kill)

    begin_get = mood_bind = None
    for node in audio.graph_nodes(editor):
        if node.get_name() == "K2Node_CallFunction_4":
            begin_get = node
        if node.get_name() == "K2Node_AddDelegate_3":
            mood_bind = node
    if begin_get is None or mood_bind is None:
        audio.fail("BeginPlay crowd nodes missing")

    audio.BPL.break_pin_links(audio.then_pin(begin_get))
    audio.BPL.break_pin_links(audio.exec_pin(mood_bind))
    audio.BPL.break_pin_links(audio.need(mood_bind, "Delegate"))
    handler = editor.create_node_from_name(
        "AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [audio.need(mood_bind, "Delegate")]
    )
    if handler is None:
        audio.fail("BeginPlay mood handler missing")
    mood_call = audio.call(editor, "HandleMood")
    audio.connect_self(editor, mood_call)
    audio.connect(audio.then_pin(handler), audio.exec_pin(mood_call))
    audio.connect(audio.need(handler, "Stand", True), audio.need(mood_call, "Stand"))
    audio.connect(audio.need(handler, "Mood", True), audio.need(mood_call, "Mood"))
    audio.connect(audio.need(handler, "OutputDelegate", True), audio.need(mood_bind, "Delegate"))

    valid = audio.call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    audio.connect(audio.need(begin_get, "ReturnValue", True), audio.need(valid, "Object"))
    gate = audio.branch(editor, audio.then_pin(begin_get), audio.need(valid, "ReturnValue", True))
    audio.connect(audio.then_pin(gate), audio.exec_pin(mood_bind))
    audio.connect(audio.need(begin_get, "ReturnValue", True), audio.self_pin(mood_bind))
    retry_call = editor.add_call_function_node("BindCrowdWhenReady")
    audio.connect_self(editor, retry_call)
    audio.connect(audio.BEL.find_else_pin(gate), audio.exec_pin(retry_call))

    do_bind = recreate_late_bind(editor)
    retry = audio.fn(bp, "BindCrowdWhenReady")
    ready = [n for n in audio.graph_nodes(retry) if n.get_class().get_name() == "K2Node_IfThenElse"][-1]
    bind_call = retry.add_call_function_node("CustomEvent_4") or retry.add_call_function_node(
        "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:CustomEvent_4"
    )
    if bind_call is None:
        audio.fail("retry cannot call CustomEvent_4")
    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() != "K2Node_VariableSet":
            continue
        if "bCrowdMoodBound" in audio.pins_of(node)[0]:
            audio.BPL.break_pin_links(audio.exec_pin(node))
            audio.BPL.break_pin_links(audio.then_pin(node))
    audio.BPL.break_pin_links(audio.then_pin(ready))
    audio.connect_self(retry, bind_call)
    audio.connect(audio.then_pin(ready), audio.exec_pin(bind_call))

    audio.compile_ok(bp, "restore mood bind")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        patch()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise