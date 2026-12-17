"""Route crowd-mood binding through CustomEvent_4; set flags only after a successful bind."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def crowd_manager_getter(editor):
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        ins, _outs = audio.pins_of(node)
        if "ActorClass" in ins:
            return node
    return None


def fix():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    getter = crowd_manager_getter(editor)
    if getter is None:
        audio.fail("BeginPlay GetActorOfClass for the crowd manager was not found")

    delegates = [
        node for node in audio.graph_nodes(editor)
        if node.get_class().get_name() == "K2Node_AddDelegate"
    ]
    if len(delegates) >= 4:
        audio.BPL.break_pin_links(audio.exec_pin(delegates[3]))
        audio.log("disabled BeginPlay mood delegate %s" % delegates[3].get_name())

    audio.BPL.break_pin_links(audio.then_pin(getter))
    start_retry = editor.add_call_function_node(
        "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:BindCrowdWhenReady"
    ) or editor.add_call_function_node("BindCrowdWhenReady")
    if start_retry is None:
        audio.fail("BeginPlay could not call BindCrowdWhenReady")
    audio.connect_self(editor, start_retry)
    audio.connect(audio.then_pin(getter), audio.exec_pin(start_retry))
    audio.log("BeginPlay always schedules BindCrowdWhenReady")

    retry = audio.fn(bp, "BindCrowdWhenReady")
    ready_gate = None
    mark = None
    old_calls = []
    for node in audio.graph_nodes(retry):
        kind = node.get_class().get_name()
        if kind == "K2Node_IfThenElse":
            ready_gate = node
        if kind == "K2Node_VariableSet":
            ins, _outs = audio.pins_of(node)
            if "bCrowdMoodBound" in ins:
                mark = node
        if kind == "K2Node_CallFunction":
            ins, _outs = audio.pins_of(node)
            if set(ins).issubset({"execute", "self", "Self"}):
                old_calls.append(node)
    if ready_gate is None:
        audio.fail("BindCrowdWhenReady has no manager-ready branch")

    if mark is not None:
        audio.BPL.break_pin_links(audio.then_pin(mark))
    for node in old_calls:
        try:
            node.destroy_node()
        except Exception:
            audio.log("could not remove %s" % node.get_name())

    bind_call = retry.add_call_function_node(
        "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:CustomEvent_4"
    ) or retry.add_call_function_node("CustomEvent_4")
    if bind_call is None:
        audio.fail("BindCrowdWhenReady could not call CustomEvent_4")
    audio.connect_self(retry, bind_call)
    audio.BPL.break_pin_links(audio.then_pin(ready_gate))
    audio.connect(audio.then_pin(ready_gate), audio.exec_pin(bind_call))
    audio.log("manager-ready path calls CustomEvent_4 before setting bCrowdMoodBound")

    crowd_print = None
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        for prop in ("InString", "in string"):
            pin = audio.BEL.find_input_pin(node, prop)
            if not audio.pin_ok(pin):
                continue
            try:
                value = str(audio.BPL.get_pin_default_value(pin)).lower()
            except Exception:
                value = ""
            if "crowd bound" in value:
                crowd_print = node
                break
    if crowd_print is None:
        audio.log("could not find the crowd-bound print; flags may stay early")
    else:
        after = audio.setter(editor, "bCrowdMoodBound")
        audio.connect(audio.then_pin(crowd_print), audio.exec_pin(after))
        audio.lit(after, "bCrowdMoodBound", "true")
        events_bound = audio.setter(editor, "bEventsBound")
        audio.connect(audio.then_pin(after), audio.exec_pin(events_bound))
        audio.lit(events_bound, "bEventsBound", "true")
        bound_line = audio.call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
        audio.connect_self(editor, bound_line)
        audio.connect(audio.then_pin(events_bound), audio.exec_pin(bound_line))
        audio.lit(bound_line, "InString", "AudioDirector bound")
        audio.log("bCrowdMoodBound is set after crowd bound")

    audio.compile_ok(bp, "cheer bind fix")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        fix()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise