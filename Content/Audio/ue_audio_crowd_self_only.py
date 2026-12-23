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
    mgr = None
    for node in audio.graph_nodes(editor):
        if node.get_name() == "K2Node_CallFunction_7":
            mgr = node
    audio.connect(audio.need(mgr, "ReturnValue", True), audio.self_pin(delegates[-1]))
    audio.compile_ok(bp, "self wire only")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    patch()