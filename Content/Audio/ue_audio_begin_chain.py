"""Log BeginPlay exec connectivity (read-only)."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def pin_linked(pin):
    try:
        return len(list(unreal.BlueprintGraphPinLibrary.get_linked_pins(
            pin, unreal.PinConnectionType.OUTPUT))) > 0
    except Exception:
        return "?"


def main():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    begin = editor.find_event_node("ReceiveBeginPlay")
    audio.log("BeginPlay then linked=%s" % pin_linked(audio.then_pin(begin)))
    for node in audio.graph_nodes(editor):
        kind = node.get_class().get_name()
        ins, outs = audio.pins_of(node)
        ref = ""
        try:
            ref = str(node.get_editor_property("FunctionReference"))
        except Exception:
            pass
        title = ""
        try:
            title = str(node.get_node_title(unreal.EEdGraphPinDirection.EGPD_MAX))
        except Exception:
            pass
        if kind == "K2Node_CallFunction" and (
            "GameState" in ref or "GetActorOfClass" in ref or "ReceiveBeginPlay" in title
        ):
            audio.log("%s in=%s out=%s ref=%s" % (node.get_name(), ins, outs, ref))
    audio.log("delegate count %d" % len(
        [n for n in audio.graph_nodes(editor) if n.get_class().get_name() == "K2Node_AddDelegate"]
    ))


if __name__ == "__main__":
    main()