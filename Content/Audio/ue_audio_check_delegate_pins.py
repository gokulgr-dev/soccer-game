import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def linked_count(pin):
    try:
        return len(list(unreal.BlueprintGraphPinLibrary.get_linked_pins(
            pin, unreal.PinConnectionType.OUTPUT)))
    except Exception:
        try:
            return len(list(unreal.BlueprintGraphPinLibrary.get_linked_to_pins(pin)))
        except Exception as exc:
            return "err:%s" % exc


def main():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_AddDelegate":
            continue
        d = audio.need(node, "Delegate")
        s = audio.self_pin(node)
        audio.log("%s delegate_links=%s self_links=%s" % (node.get_name(), linked_count(d), linked_count(s)))
    unreal.BlueprintEditorLibrary.remove_unused_nodes(bp)
    audio.log("remove_unused_nodes done")
    audio.compile_ok(bp, "after remove unused")


if __name__ == "__main__":
    try:
        main()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise