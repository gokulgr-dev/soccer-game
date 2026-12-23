"""Clean duplicated crowd-bind nodes and restore a compiling graph."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def try_remove(editor, node):
    for target in (editor, node):
        for name in ("remove_node", "remove_nodes", "destroy_node", "delete_node"):
            fn = getattr(target, name, None)
            if fn is None:
                continue
            try:
                fn(node)
                audio.log("removed %s via %s.%s" % (node.get_name(), target.__class__.__name__, name))
                return True
            except Exception:
                continue
    return False


def clean_retry(bp):
    retry = audio.fn(bp, "BindCrowdWhenReady")
    ready_gate = [
        n for n in audio.graph_nodes(retry)
        if n.get_class().get_name() == "K2Node_IfThenElse"
    ][-1]
    bind_call = None
    remove = []
    for node in audio.graph_nodes(retry):
        kind = node.get_class().get_name()
        if kind != "K2Node_CallFunction":
            continue
        ins, outs = audio.pins_of(node)
        if ins == ["execute", "self"] and outs == ["then"]:
            bind_call = node
            continue
        if "Event" in ins and "Location" in ins:
            remove.append(node)
        if ins.count("Stand") and "Mood" in ins:
            remove.append(node)
        if "FunctionName" in ins and "Object" in ins:
            remove.append(node)
    for node in remove:
        try_remove(retry, node)
    if bind_call is None:
        bind_call = retry.add_call_function_node("CustomEvent_4")
    audio.BPL.break_pin_links(audio.then_pin(ready_gate))
    audio.connect_self(retry, bind_call)
    audio.connect(audio.then_pin(ready_gate), audio.exec_pin(bind_call))
    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() != "K2Node_VariableSet":
            continue
        ins, _ = audio.pins_of(node)
        if "bCrowdMoodBound" in ins:
            audio.BPL.break_pin_links(audio.exec_pin(node))
            audio.BPL.break_pin_links(audio.then_pin(node))


def clean_begin(bp):
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    begin_get = None
    mood_bind = None
    mood_handler_begin = None
    mood_handler_late = None
    mood_bind_late = None
    do_bind = None
    mgr_late = None
    for node in audio.graph_nodes(editor):
        name = node.get_name()
        kind = node.get_class().get_name()
        if name == "K2Node_CallFunction_4":
            begin_get = node
        if name == "K2Node_AddDelegate_3":
            mood_bind = node
        if name == "K2Node_AddDelegate_4":
            mood_bind_late = node
        if name == "K2Node_CustomEvent_4":
            do_bind = node
        if name == "K2Node_CallFunction_7":
            mgr_late = node
        if kind == "K2Node_CustomEvent" and audio.pins_of(node)[1] == ["OutputDelegate", "then", "Stand", "Mood"]:
            if mood_handler_begin is None:
                mood_handler_begin = node
            else:
                mood_handler_late = node
    if not all((begin_get, mood_bind, mood_bind_late, do_bind, mgr_late, mood_handler_begin, mood_handler_late)):
        audio.fail("missing expected crowd nodes")

    audio.connect(audio.need(mood_handler_begin, "OutputDelegate", True), audio.need(mood_bind, "Delegate"))
    audio.connect(audio.need(mood_handler_late, "OutputDelegate", True), audio.need(mood_bind_late, "Delegate"))
    audio.connect(audio.need(begin_get, "ReturnValue", True), audio.self_pin(mood_bind))
    audio.connect(audio.need(mgr_late, "ReturnValue", True), audio.self_pin(mood_bind_late))

    for node in audio.graph_nodes(editor):
        if node.get_name() in (
            "K2Node_IfThenElse_0", "K2Node_IfThenElse_1", "K2Node_IfThenElse_2",
            "K2Node_VariableSet_2", "K2Node_VariableSet_3",
            "K2Node_CallFunction_11", "K2Node_CallFunction_12",
            "K2Node_CallFunction_14", "K2Node_CallFunction_16", "K2Node_CallFunction_17",
        ):
            try_remove(editor, node)

    audio.BPL.break_pin_links(audio.then_pin(begin_get))
    valid = audio.call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    audio.connect(audio.need(begin_get, "ReturnValue", True), audio.need(valid, "Object"))
    gate = audio.branch(editor, audio.then_pin(begin_get), audio.need(valid, "ReturnValue", True))
    audio.BPL.break_pin_links(audio.exec_pin(mood_bind))
    audio.connect(audio.then_pin(gate), audio.exec_pin(mood_bind))
    retry_call = editor.add_call_function_node("BindCrowdWhenReady")
    audio.connect_self(editor, retry_call)
    audio.connect(audio.BEL.find_else_pin(gate), audio.exec_pin(retry_call))

    for node in audio.graph_nodes(editor):
        if node.get_class() != "K2Node_CallFunction":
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
        note = audio.call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
        audio.connect_self(editor, note)
        audio.connect(audio.then_pin(events), audio.exec_pin(note))
        audio.lit(note, "InString", "AudioDirector bound")
        break


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    clean_begin(bp)
    clean_retry(bp)
    audio.compile_ok(bp, "graph clean")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        patch()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise