"""Minimal fix: crowd manager actor on late OnCrowdMood bind; retry calls CustomEvent_4 without pre-flag."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    delegates = [
        n for n in audio.graph_nodes(editor)
        if n.get_class().get_name() == "K2Node_AddDelegate"
    ]
    mood_late = delegates[-1]
    mgr_late = None
    for node in audio.graph_nodes(editor):
        if node.get_name() == "K2Node_CallFunction_7":
            mgr_late = node
            break
    if mgr_late is None:
        audio.fail("K2Node_CallFunction_7 missing")
    audio.connect(audio.need(mgr_late, "ReturnValue", True), audio.self_pin(mood_late))
    audio.log("late OnCrowdMood bind uses manager actor")

    retry = audio.fn(bp, "BindCrowdWhenReady")
    ready_gate = [
        n for n in audio.graph_nodes(retry)
        if n.get_class().get_name() == "K2Node_IfThenElse"
    ][-1]
    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() != "K2Node_VariableSet":
            continue
        ins, _ = audio.pins_of(node)
        if "bCrowdMoodBound" in ins:
            audio.BPL.break_pin_links(audio.exec_pin(node))
            audio.BPL.break_pin_links(audio.then_pin(node))

    bind_call = None
    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        ins, outs = audio.pins_of(node)
        if ins == ["execute", "self"] and outs == ["then"]:
            bind_call = node
    if bind_call is None:
        bind_call = retry.add_call_function_node("CustomEvent_4")
    audio.BPL.break_pin_links(audio.then_pin(ready_gate))
    audio.connect_self(retry, bind_call)
    audio.connect(audio.then_pin(ready_gate), audio.exec_pin(bind_call))

    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        pin = audio.find_pin(node, ("InString", "in string"), False)
        if not audio.pin_ok(pin):
            continue
        try:
            if "crowd bound" not in str(audio.BPL.get_pin_default_value(pin)).lower():
                continue
        except Exception:
            continue
        flag = audio.setter(editor, "bCrowdMoodBound")
        audio.connect(audio.then_pin(node), audio.exec_pin(flag))
        audio.lit(flag, "bCrowdMoodBound", "true")
        events = audio.setter(editor, "bEventsBound")
        audio.connect(audio.then_pin(flag), audio.exec_pin(events))
        audio.lit(events, "bEventsBound", "true")
        bound = audio.call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
        audio.connect_self(editor, bound)
        audio.connect(audio.then_pin(events), audio.exec_pin(bound))
        audio.lit(bound, "InString", "AudioDirector bound")
        audio.log("flags after crowd-bound print")
        break

    audio.BPL.break_pin_links(audio.exec_pin(delegates[3]))
    begin_get = None
    for node in audio.graph_nodes(editor):
        if node.get_name() == "K2Node_CallFunction_4":
            begin_get = node
    if begin_get is not None:
        audio.BPL.break_pin_links(audio.then_pin(begin_get))
        valid = audio.call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
        audio.connect(audio.need(begin_get, "ReturnValue", True), audio.need(valid, "Object"))
        gate = audio.branch(editor, audio.then_pin(begin_get), audio.need(valid, "ReturnValue", True))
        audio.connect(audio.then_pin(gate), audio.exec_pin(delegates[3]))
        audio.connect(audio.need(begin_get, "ReturnValue", True), audio.self_pin(delegates[3]))
        retry_call = editor.add_call_function_node("BindCrowdWhenReady")
        audio.connect_self(editor, retry_call)
        audio.connect(audio.BEL.find_else_pin(gate), audio.exec_pin(retry_call))
        audio.log("BeginPlay mood bind when manager ready")

    audio.compile_ok(bp, "crowd min fix")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        patch()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise