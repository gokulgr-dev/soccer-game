"""Ensure every OnCrowdMood bind node has a delegate handler wired."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def ensure_handler(editor, bind_node, prefer=None):
    audio.BPL.break_pin_links(audio.need(bind_node, "Delegate"))
    handler = prefer
    if handler is None:
        handler = editor.create_node_from_name(
            "AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [audio.need(bind_node, "Delegate")]
        )
    if handler is None:
        audio.fail("no handler for %s" % bind_node.get_name())
    audio.connect(audio.need(handler, "OutputDelegate", True), audio.need(bind_node, "Delegate"))
    mood_call = None
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        ins, outs = audio.pins_of(node)
        if set(ins) >= {"execute", "self", "Stand", "Mood"} and outs == ["then"]:
            try:
                linked = list(audio.BPL.get_linked_pins(audio.exec_pin(node), unreal.PinConnectionType.INPUT))
            except Exception:
                linked = []
            for pin in linked:
                if pin.get_owning_node().get_name() == handler.get_name():
                    mood_call = node
                    break
    if mood_call is None:
        mood_call = audio.call(editor, "HandleMood")
        audio.connect_self(editor, mood_call)
        audio.connect(audio.then_pin(handler), audio.exec_pin(mood_call))
        audio.connect(audio.need(handler, "Stand", True), audio.need(mood_call, "Stand"))
        audio.connect(audio.need(handler, "Mood", True), audio.need(mood_call, "Mood"))
    audio.log("handler ready for %s via %s" % (bind_node.get_name(), handler.get_name()))
    return handler


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    nodes = {n.get_name(): n for n in audio.graph_nodes(editor)}
    bind3 = nodes.get("K2Node_AddDelegate_3")
    bind4 = nodes.get("K2Node_AddDelegate_4")
    if bind3:
        audio.BPL.break_pin_links(audio.exec_pin(bind3))
        ensure_handler(editor, bind3, nodes.get("K2Node_CustomEvent_3"))
    if bind4:
        ensure_handler(editor, bind4, nodes.get("K2Node_CustomEvent_6") or nodes.get("K2Node_CustomEvent_5"))
        mgr = nodes.get("K2Node_CallFunction_7")
        if mgr:
            audio.connect(audio.need(mgr, "ReturnValue", True), audio.self_pin(bind4))
        do_bind = nodes.get("K2Node_CustomEvent_4")
        if do_bind and mgr:
            audio.connect(audio.then_pin(do_bind), audio.exec_pin(mgr))
            audio.connect(audio.then_pin(mgr), audio.exec_pin(bind4))
    begin_get = nodes.get("K2Node_CallFunction_4")
    if begin_get:
        audio.BPL.break_pin_links(audio.then_pin(begin_get))
        call = editor.add_call_function_node("BindCrowdWhenReady")
        audio.connect_self(editor, call)
        audio.connect(audio.then_pin(begin_get), audio.exec_pin(call))
    audio.compile_ok(bp, "all mood binds")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        patch()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise