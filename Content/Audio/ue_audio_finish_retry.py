import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def parameterless(editor):
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CustomEvent":
            continue
        if audio.pins_of(node)[1] == ["OutputDelegate", "then"]:
            return node
    return None


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    retry = audio.fn(bp, "BindCrowdWhenReady")
    evt_graph = unreal.BlueprintGraphEditor.get_graph_editor(audio.BEL.find_event_graph(bp))
    do_bind = parameterless(evt_graph)
    if do_bind is None:
        audio.fail("no parameterless custom event")
    audio.log("do_bind event %s" % do_bind.get_name())
    ready = [n for n in audio.graph_nodes(retry) if n.get_class().get_name() == "K2Node_IfThenElse"][-1]
    paths = [
        "CustomEvent_4",
        "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:CustomEvent_4",
        do_bind.get_name(),
    ]
    bind_call = None
    for path in paths:
        bind_call = retry.add_call_function_node(path)
        if bind_call and audio.pins_of(bind_call)[0]:
            audio.log("retry calls %s" % path)
            break
    if bind_call is None or not audio.pins_of(bind_call)[0]:
        audio.fail("retry call node invalid")
    audio.BPL.break_pin_links(audio.then_pin(ready))
    audio.connect_self(retry, bind_call)
    audio.connect(audio.then_pin(ready), audio.exec_pin(bind_call))
    audio.compile_ok(bp, "finish retry")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    patch()