"""Remove orphan nodes that break BP_AudioDirector compile."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def destroy_if_orphan(editor, node):
    try:
        node.destroy_node()
        audio.log("removed %s" % node.get_name())
        return True
    except Exception as exc:
        audio.log("could not remove %s: %s" % (node.get_name(), exc))
        return False


def repair_graph(editor, label):
    remove = []
    for node in audio.graph_nodes(editor):
        kind = node.get_class().get_name()
        if kind != "K2Node_CallFunction":
            continue
        ins, outs = audio.pins_of(node)
        if ins == ["execute", "self", "Event", "Location"] and outs == ["then"]:
            remove.append(node)
        if ins == ["execute", "self", "Stand", "Mood"] and outs == ["then"]:
            remove.append(node)
        if "FunctionName" in ins and "Object" in ins:
            pin = audio.BEL.find_input_pin(node, "FunctionName")
            try:
                fn = str(audio.BPL.get_pin_default_value(pin))
            except Exception:
                fn = ""
            if fn == "CustomEvent_4" and kind == "K2Node_CallFunction":
                exec_pin = audio.exec_pin(node)
                try:
                    linked = bool(list(audio.BPL.get_linked_pins(exec_pin, unreal.EPinResolveType.Input)))
                except Exception:
                    linked = True
                if not linked:
                    remove.append(node)
    for node in remove:
        destroy_if_orphan(editor, node)


def repair():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    repair_graph(unreal.BlueprintGraphEditor.get_graph_editor(graph), "EventGraph")
    retry = audio.fn(bp, "BindCrowdWhenReady")
    repair_graph(retry, "BindCrowdWhenReady")
    audio.compile_ok(bp, "bp repair")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        repair()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise