"""Recover crowd mood binding using event-graph-only patterns (safe for commandlet)."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def find_node(editor, name):
    for node in audio.graph_nodes(editor):
        if node.get_name() == name:
            return node
    return None


def parameterless_bind_event(editor):
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CustomEvent":
            continue
        if audio.pins_of(node)[1] == ["OutputDelegate", "then"]:
            return node
    return None


def wire_late_bind_chain(editor):
    """Ensure CustomEvent_4 -> manager lookup -> OnCrowdMood bind is valid."""
    do_bind = parameterless_bind_event(editor)
    if do_bind is None:
        audio.fail("parameterless bind custom event missing")
    mgr = None
    mood_bind = None
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        ins, _ = audio.pins_of(node)
        if "ActorClass" not in ins or node.get_name() == "K2Node_CallFunction_4":
            continue
        try:
            pin = audio.BEL.find_input_pin(node, "ActorClass")
            if "SoccerCrowdManager" in str(audio.BPL.get_pin_default_value(pin)):
                mgr = node
        except Exception:
            if mgr is None and node.get_name() == "K2Node_CallFunction_7":
                mgr = node
    delegates = [n for n in audio.graph_nodes(editor) if n.get_class().get_name() == "K2Node_AddDelegate"]
    if len(delegates) < 5:
        audio.fail("expected 5 AddDelegate nodes, got %d" % len(delegates))
    mood_bind = delegates[-1]
    if mgr is None:
        mgr = find_node(editor, "K2Node_CallFunction_7")
    if mgr is None:
        audio.fail("late crowd manager lookup node missing")

    audio.BPL.break_pin_links(audio.need(mood_bind, "Delegate"))
    handler = editor.create_node_from_name(
        "AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [audio.need(mood_bind, "Delegate")]
    )
    if handler is None:
        for node in audio.graph_nodes(editor):
            if node.get_class().get_name() == "K2Node_CustomEvent" and "Stand" in audio.pins_of(node)[1]:
                handler = node
                break
    if handler is None:
        audio.fail("could not create or find mood handler")
    audio.connect(audio.need(handler, "OutputDelegate", True), audio.need(mood_bind, "Delegate"))
    call = audio.call(editor, "HandleMood")
    audio.connect_self(editor, call)
    audio.connect(audio.then_pin(handler), audio.exec_pin(call))
    audio.connect(audio.need(handler, "Stand", True), audio.need(call, "Stand"))
    audio.connect(audio.need(handler, "Mood", True), audio.need(call, "Mood"))
    audio.connect(audio.need(mgr, "ReturnValue", True), audio.self_pin(mood_bind))
    already = audio.branch(editor, audio.then_pin(do_bind), audio.need(audio.getter(editor, "bCrowdMoodBound"), "bCrowdMoodBound", True))
    audio.connect(audio.BEL.find_else_pin(already), audio.exec_pin(mgr))
    audio.connect(audio.then_pin(mgr), audio.exec_pin(mood_bind))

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
        note = audio.call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
        audio.connect_self(editor, note)
        audio.connect(audio.then_pin(mood_bind), audio.exec_pin(note))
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
    return do_bind


def ensure_timer_bind(editor, bp, bind_event):
    """Function sets bRequestCrowdBind; event-graph timer invokes the bind custom event."""
    try:
        editor.add_member_variable("bRequestCrowdBind", audio.basic("bool"), "false")
    except Exception:
        pass

    retry = audio.fn(bp, "BindCrowdWhenReady")
    ready = [n for n in audio.graph_nodes(retry) if n.get_class().get_name() == "K2Node_IfThenElse"][-1]
    for node in list(audio.graph_nodes(retry)):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        ins, outs = audio.pins_of(node)
        if ins == ["execute", "self"] and outs == ["then"]:
            try:
                retry.remove_nodes([node])
            except Exception:
                audio.BPL.break_pin_links(audio.exec_pin(node))
    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() == "K2Node_VariableSet":
            ins, _ = audio.pins_of(node)
            if "bCrowdMoodBound" in ins:
                audio.BPL.break_pin_links(audio.exec_pin(node))
                audio.BPL.break_pin_links(audio.then_pin(node))
    req = audio.setter(retry, "bRequestCrowdBind")
    audio.connect(audio.then_pin(ready), audio.exec_pin(req))
    audio.lit(req, "bRequestCrowdBind", "true")

    proc = editor.create_node_from_name("AddEvent|AddCustomEvent...", unreal.Vector2D(3400, 1200), [])
    if proc is None:
        audio.fail("could not add ProcessCrowdBindRequest")
    try:
        proc.set_editor_property("CustomFunctionName", "ProcessCrowdBindRequest")
    except Exception:
        pass
    bound = audio.getter(editor, "bCrowdMoodBound")
    pending = audio.getter(editor, "bRequestCrowdBind")
    gate_a = audio.branch(editor, audio.then_pin(proc), audio.need(bound, "bCrowdMoodBound", True))
    gate_b = audio.branch(editor, audio.BEL.find_else_pin(gate_a), audio.need(pending, "bRequestCrowdBind", True))
    call_bind = None
    for path in ("CustomEvent_4", "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:CustomEvent_4"):
        call_bind = editor.add_call_function_node(path)
        if call_bind is not None and audio.pins_of(call_bind)[0]:
            break
    if call_bind is None:
        audio.fail("ProcessCrowdBindRequest cannot call bind event")
    audio.connect_self(editor, call_bind)
    audio.connect(audio.then_pin(gate_b), audio.exec_pin(call_bind))
    clear = audio.setter(editor, "bRequestCrowdBind")
    audio.connect(audio.then_pin(call_bind), audio.exec_pin(clear))
    audio.lit(clear, "bRequestCrowdBind", "false")

    start_retry = None
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        ins, _ = audio.pins_of(node)
        if set(ins).issubset({"execute", "self", "Self"}):
            pin = audio.BEL.find_input_pin(node, "self")
            try:
                ref = str(audio.BPL.get_pin_default_value(pin))
            except Exception:
                ref = ""
            if "BindCrowdWhenReady" in ref or node.get_name() in ("K2Node_CallFunction_11", "K2Node_CallFunction_12"):
                start_retry = node
    timer = audio.call(editor, "/Script/Engine.KismetSystemLibrary.K2_SetTimer")
    audio.connect_self(editor, timer)
    if start_retry is not None:
        audio.connect(audio.then_pin(start_retry), audio.exec_pin(timer))
    else:
        begin = editor.find_event_node("ReceiveBeginPlay")
        audio.connect(audio.then_pin(begin), audio.exec_pin(timer))
    audio.lit(timer, "FunctionName", "ProcessCrowdBindRequest")
    audio.lit(timer, "Time", "0.1")
    audio.lit(timer, "bLooping", "true")


def fix_beginplay(editor, bp):
    begin_mgr = find_node(editor, "K2Node_CallFunction_4")
    mood_begin = find_node(editor, "K2Node_AddDelegate_3")
    if begin_mgr is None or mood_begin is None:
        audio.log("BeginPlay crowd nodes missing; leaving BeginPlay retry-only")
        return
    audio.BPL.break_pin_links(audio.exec_pin(mood_begin))
    audio.BPL.break_pin_links(audio.need(mood_begin, "Delegate"))
    handler = editor.create_node_from_name(
        "AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [audio.need(mood_begin, "Delegate")]
    )
    if handler:
        audio.connect(audio.need(handler, "OutputDelegate", True), audio.need(mood_begin, "Delegate"))
        call = audio.call(editor, "HandleMood")
        audio.connect_self(editor, call)
        audio.connect(audio.then_pin(handler), audio.exec_pin(call))
        audio.connect(audio.need(handler, "Stand", True), audio.need(call, "Stand"))
        audio.connect(audio.need(handler, "Mood", True), audio.need(call, "Mood"))
    audio.BPL.break_pin_links(audio.then_pin(begin_mgr))
    valid = audio.call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    audio.connect(audio.need(begin_mgr, "ReturnValue", True), audio.need(valid, "Object"))
    gate = audio.branch(editor, audio.then_pin(begin_mgr), audio.need(valid, "ReturnValue", True))
    audio.connect(audio.then_pin(gate), audio.exec_pin(mood_begin))
    audio.connect(audio.need(begin_mgr, "ReturnValue", True), audio.self_pin(mood_begin))
    begin_flag = audio.setter(editor, "bCrowdMoodBound")
    audio.connect(audio.then_pin(mood_begin), audio.exec_pin(begin_flag))
    audio.lit(begin_flag, "bCrowdMoodBound", "true")
    start = editor.add_call_function_node("BindCrowdWhenReady")
    audio.connect_self(editor, start)
    audio.connect(audio.BEL.find_else_pin(gate), audio.exec_pin(start))


def main():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    status = str(bp.get_editor_property("status"))
    audio.log("initial status %s" % status)
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    bind_event = wire_late_bind_chain(editor)
    fix_beginplay(editor, bp)
    ensure_timer_bind(editor, bp, bind_event)
    audio.compile_ok(bp, "recover cheer")
    if "BS_UP_TO_DATE" not in str(bp.get_editor_property("status")):
        audio.fail("refusing save; blueprint not UP_TO_DATE")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        main()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise