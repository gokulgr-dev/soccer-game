"""Use a K2 timer to invoke CustomEvent_4 and set flags after the bind."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def parameterless_event(editor):
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CustomEvent":
            continue
        _, outs = audio.pins_of(node)
        if outs == ["OutputDelegate", "then"]:
            return node
    return None


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    cheer_evt = parameterless_event(editor)
    if cheer_evt is None:
        audio.fail("CustomEvent_4 not found")

    delegates = [n for n in audio.graph_nodes(editor) if n.get_class().get_name() == "K2Node_AddDelegate"]
    bind_node = delegates[-1] if delegates else None
    if bind_node is None:
        audio.fail("no crowd mood AddDelegate found")

    note = None
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        pin = audio.BEL.find_input_pin(node, "InString")
        if not audio.pin_ok(pin):
            continue
        try:
            if "crowd bound" in str(audio.BPL.get_pin_default_value(pin)).lower():
                note = node
                break
        except Exception:
            continue

    if note is not None:
        flag = audio.setter(editor, "bCrowdMoodBound")
        audio.connect(audio.then_pin(note), audio.exec_pin(flag))
        audio.lit(flag, "bCrowdMoodBound", "true")
        events = audio.setter(editor, "bEventsBound")
        audio.connect(audio.then_pin(flag), audio.exec_pin(events))
        audio.lit(events, "bEventsBound", "true")
        bound = audio.call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
        audio.connect_self(editor, bound)
        audio.connect(audio.then_pin(events), audio.exec_pin(bound))
        audio.lit(bound, "InString", "AudioDirector bound")
        audio.log("flags wired after crowd-bound print")
    else:
        after_bind = audio.setter(editor, "bCrowdMoodBound")
        audio.connect(audio.then_pin(bind_node), audio.exec_pin(after_bind))
        audio.lit(after_bind, "bCrowdMoodBound", "true")
        audio.log("flags wired after mood AddDelegate (no print found)")

    retry = audio.fn(bp, "BindCrowdWhenReady")
    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        pin = audio.BEL.find_input_pin(node, "FunctionName")
        if not audio.pin_ok(pin):
            continue
        try:
            if "BindCrowdWhenReady" not in str(audio.BPL.get_pin_default_value(pin)):
                continue
        except Exception:
            continue
        pin = audio.BEL.find_input_pin(node, "FunctionName")
        if audio.pin_ok(pin):
            audio.BPL.set_pin_value(pin, "CustomEvent_4")
            audio.log("retry timer invokes CustomEvent_4")

    ready = None
    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() == "K2Node_IfThenElse":
            ready = node
    if ready is not None:
        timer = audio.call(retry, "/Script/Engine.KismetSystemLibrary.K2_SetTimer")
        audio.connect_self(retry, timer)
        audio.connect(audio.then_pin(ready), audio.exec_pin(timer))
        audio.lit(timer, "FunctionName", "CustomEvent_4")
        audio.lit(timer, "Time", "0.01")
        audio.lit(timer, "bLooping", "false")
        audio.log("manager-ready path schedules CustomEvent_4")

    audio.compile_ok(bp, "timer fix")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        patch()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise