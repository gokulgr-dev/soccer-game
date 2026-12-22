"""Point BindCrowdWhenReady at the parameterless DoBindCrowd custom event."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def rewire():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    retry = audio.fn(bp, "BindCrowdWhenReady")
    mark = None
    old_call = None
    for node in audio.graph_nodes(retry):
        kind = node.get_class().get_name()
        if kind == "K2Node_VariableSet":
            ins, _outs = audio.pins_of(node)
            if "bCrowdMoodBound" in ins:
                mark = node
        if kind == "K2Node_CallFunction":
            ins, _outs = audio.pins_of(node)
            if ins == ["execute", "self"]:
                old_call = node
    if mark is None or old_call is None:
        audio.log("mark=%s old_call=%s" % (mark, old_call))
        audio.fail("could not find the retry call to replace")

    new_call = None
    for path in ("CustomEvent_4", "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:CustomEvent_4"):
        new_call = retry.add_call_function_node(path)
        if new_call:
            audio.log("retry now calls %s" % path)
            break
    if new_call is None:
        audio.fail("CustomEvent_4 call was not created")

    audio.BPL.break_pin_links(audio.then_pin(mark))
    try:
        old_call.destroy_node()
    except Exception:
        try:
            retry.destroy_node(old_call)
        except Exception as exc:
            audio.log("old call left in graph: %s" % exc)

    audio.connect_self(retry, new_call)
    audio.connect(audio.then_pin(mark), audio.exec_pin(new_call))
    audio.compile_ok(bp, "crowd rewire")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        rewire()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise