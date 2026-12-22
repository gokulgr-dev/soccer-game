"""Recreate the late OnCrowdMood handler via AddEvent from the delegate pin."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    do_bind = None
    bind_node = None
    mgr = None
    for node in audio.graph_nodes(editor):
        if node.get_name() == "K2Node_CustomEvent_4":
            do_bind = node
        if node.get_name() == "K2Node_AddDelegate_4":
            bind_node = node
        if node.get_name() == "K2Node_CallFunction_7":
            mgr = node
    if not all((do_bind, bind_node, mgr)):
        audio.fail("late bind chain nodes missing")

    audio.BPL.break_pin_links(audio.need(bind_node, "Delegate"))
    new_handler = editor.create_node_from_name(
        "AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [audio.need(bind_node, "Delegate")]
    )
    if new_handler is None:
        audio.fail("could not spawn mood handler from delegate pin")
    audio.log("new handler %s pins %s" % (new_handler.get_name(), audio.pins_of(new_handler)))
    audio.connect(audio.need(new_handler, "OutputDelegate", True), audio.need(bind_node, "Delegate"))
    handler_call = audio.call(editor, "HandleMood")
    audio.connect_self(editor, handler_call)
    audio.connect(audio.then_pin(new_handler), audio.exec_pin(handler_call))
    audio.connect(audio.need(new_handler, "Stand", True), audio.need(handler_call, "Stand"))
    audio.connect(audio.need(new_handler, "Mood", True), audio.need(handler_call, "Mood"))
    audio.connect(audio.need(mgr, "ReturnValue", True), audio.self_pin(bind_node))
    audio.connect(audio.then_pin(do_bind), audio.exec_pin(mgr))
    audio.connect(audio.then_pin(mgr), audio.exec_pin(bind_node))
    note = audio.call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
    audio.connect_self(editor, note)
    audio.connect(audio.then_pin(bind_node), audio.exec_pin(note))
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

    audio.compile_ok(bp, "late mood rebind")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        patch()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise