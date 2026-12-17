import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    for node in audio.graph_nodes(editor):
        if node.get_name() == "K2Node_AddDelegate_3":
            audio.BPL.break_pin_links(audio.exec_pin(node))
            audio.log("broke exec on AddDelegate_3")
    begin_get = None
    for node in audio.graph_nodes(editor):
        if node.get_name() == "K2Node_CallFunction_4":
            begin_get = node
    if begin_get:
        audio.BPL.break_pin_links(audio.then_pin(begin_get))
        call = editor.add_call_function_node("BindCrowdWhenReady")
        audio.connect_self(editor, call)
        audio.connect(audio.then_pin(begin_get), audio.exec_pin(call))
    mood_late = None
    handler = None
    mgr = None
    for node in audio.graph_nodes(editor):
        if node.get_name() == "K2Node_AddDelegate_4":
            mood_late = node
        if node.get_name() == "K2Node_CustomEvent_5":
            handler = node
        if node.get_name() == "K2Node_CallFunction_7":
            mgr = node
    if all((mood_late, handler, mgr)):
        audio.connect(audio.need(handler, "OutputDelegate", True), audio.need(mood_late, "Delegate"))
        audio.connect(audio.need(mgr, "ReturnValue", True), audio.self_pin(mood_late))
    audio.compile_ok(bp, "disable begin mood")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    patch()