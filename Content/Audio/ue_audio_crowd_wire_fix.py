"""Wire crowd manager to OnCrowdMood bind; restore BeginPlay valid-manager path; clean retry graph."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def find_custom_event(editor, output_pins):
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CustomEvent":
            continue
        _, outs = audio.pins_of(node)
        if outs == output_pins:
            return node
    return None


def wire_flags_after_crowd_bound(editor):
    note = None
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        pin = audio.find_pin(node, ("InString", "in string"), False)
        if not audio.pin_ok(pin):
            continue
        try:
            if "crowd bound" in str(audio.BPL.get_pin_default_value(pin)).lower():
                note = node
                break
        except Exception:
            continue
    if note is None:
        audio.log("crowd-bound print not found; skipping flag wiring on late bind")
        return
    try:
        after = list(audio.BPL.get_linked_to_pins(audio.then_pin(note)))
        if after:
            owner = after[0].get_owning_node()
            if owner.get_class().get_name() == "K2Node_VariableSet":
                audio.log("flags already chained after crowd-bound print")
                return
    except Exception:
        pass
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


def fix_event_graph(bp):
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    do_bind = find_custom_event(editor, ["OutputDelegate", "then"])
    if do_bind is None:
        audio.fail("parameterless DoBind custom event not found")

    delegates = [
        n for n in audio.graph_nodes(editor)
        if n.get_class().get_name() == "K2Node_AddDelegate"
    ]
    if len(delegates) < 4:
        audio.fail("expected BeginPlay mood AddDelegate on EventGraph")
    mood_begin = delegates[3]
    mood_late = delegates[-1]

    mgr_late = None
    for name in ("K2Node_CallFunction_7",):
        for node in audio.graph_nodes(editor):
            if node.get_name() == name:
                mgr_late = node
                break
    if mgr_late is None:
        try:
            for link in audio.BPL.get_linked_to_pins(audio.then_pin(do_bind)):
                mgr_late = link.get_owning_node()
                break
        except Exception:
            pass
    if mgr_late is None:
        for node in audio.graph_nodes(editor):
            if node.get_class().get_name() != "K2Node_CallFunction":
                continue
            ins, _outs = audio.pins_of(node)
            if "ActorClass" not in ins or node.get_name() == "K2Node_CallFunction_4":
                continue
            mgr_late = node
            break
    if mgr_late is None:
        audio.fail("late bind GetActorOfClass not found")

    audio.connect(audio.need(mgr_late, "ReturnValue", True), audio.self_pin(mood_late))
    audio.log("wired crowd manager to late OnCrowdMood bind")

    begin_get = None
    for node in audio.graph_nodes(editor):
        if node.get_name() == "K2Node_CallFunction_4":
            begin_get = node
            break
    if begin_get is None:
        audio.fail("BeginPlay crowd GetActorOfClass not found")

    audio.BPL.break_pin_links(audio.then_pin(begin_get))
    valid = audio.call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    audio.connect(audio.need(begin_get, "ReturnValue", True), audio.need(valid, "Object"))
    gate = audio.branch(editor, audio.then_pin(begin_get), audio.need(valid, "ReturnValue", True))
    audio.BPL.break_pin_links(audio.exec_pin(mood_begin))
    audio.connect(audio.then_pin(gate), audio.exec_pin(mood_begin))
    audio.connect(audio.need(begin_get, "ReturnValue", True), audio.self_pin(mood_begin))
    try:
        nxt = list(audio.BPL.get_linked_to_pins(audio.then_pin(mood_begin)))[0].get_owning_node()
        if nxt.get_class().get_name() == "K2Node_VariableSet":
            flag = audio.setter(editor, "bCrowdMoodBound")
            audio.BPL.break_pin_links(audio.then_pin(mood_begin))
            audio.connect(audio.then_pin(mood_begin), audio.exec_pin(flag))
            audio.lit(flag, "bCrowdMoodBound", "true")
            audio.connect(audio.then_pin(flag), audio.exec_pin(nxt))
            audio.log("BeginPlay mood bind sets bCrowdMoodBound")
    except Exception as exc:
        audio.log("BeginPlay bCrowdMoodBound insert skipped: %s" % exc)

    start_retry = editor.add_call_function_node(
        "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:BindCrowdWhenReady"
    ) or editor.add_call_function_node("BindCrowdWhenReady")
    if start_retry is None:
        audio.fail("could not call BindCrowdWhenReady from BeginPlay")
    audio.connect_self(editor, start_retry)
    audio.connect(audio.BEL.find_else_pin(gate), audio.exec_pin(start_retry))
    audio.log("BeginPlay immediate bind when manager exists; else retry")

    wire_flags_after_crowd_bound(editor)


def fix_retry(bp):
    retry = audio.fn(bp, "BindCrowdWhenReady")
    ifthen = [
        n for n in audio.graph_nodes(retry)
        if n.get_class().get_name() == "K2Node_IfThenElse"
    ]
    if len(ifthen) < 3:
        audio.fail("BindCrowdWhenReady branch layout unexpected")
    ready_gate = ifthen[2]

    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() != "K2Node_VariableSet":
            continue
        ins, _ = audio.pins_of(node)
        if "bCrowdMoodBound" not in ins:
            continue
        audio.BPL.break_pin_links(audio.exec_pin(node))
        audio.BPL.break_pin_links(audio.then_pin(node))

    bind_call = None
    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        ins, outs = audio.pins_of(node)
        if set(ins) == {"execute", "self"} and outs == ["then"]:
            bind_call = node
            break
    if bind_call is None:
        bind_call = retry.add_call_function_node(
            "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:CustomEvent_4"
        ) or retry.add_call_function_node("CustomEvent_4")
    if bind_call is None:
        audio.fail("BindCrowdWhenReady cannot call CustomEvent_4")

    audio.BPL.break_pin_links(audio.then_pin(ready_gate))
    audio.connect_self(retry, bind_call)
    audio.connect(audio.then_pin(ready_gate), audio.exec_pin(bind_call))

    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() != "K2Node_PromotableOperator":
            continue
        bpin = audio.BEL.find_input_pin(node, "B")
        if not audio.pin_ok(bpin):
            continue
        try:
            if str(audio.BPL.get_pin_default_value(bpin)).strip() in ("40", "40.0"):
                audio.BPL.set_pin_value(bpin, "120")
                audio.log("retry budget raised to 120")
        except Exception:
            continue


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    fix_event_graph(bp)
    fix_retry(bp)
    audio.compile_ok(bp, "crowd wire fix")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        patch()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise