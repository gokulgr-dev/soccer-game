"""Reconnect OnCrowdMood delegate pins and wire manager self on late bind."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def mood_handler(editor):
    for node in audio.graph_nodes(editor):
        if node.get_class().get_name() != "K2Node_CustomEvent":
            continue
        _, outs = audio.pins_of(node)
        if outs == ["OutputDelegate", "then", "Stand", "Mood"]:
            return node
    return None


def wire_mood_bind(editor, bind_node, handler):
    audio.connect(audio.need(handler, "OutputDelegate", True), audio.need(bind_node, "Delegate"))
    audio.log("delegate wired %s -> %s" % (handler.get_name(), bind_node.get_name()))


def patch():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    handlers = [
        n for n in audio.graph_nodes(editor)
        if n.get_class().get_name() == "K2Node_CustomEvent"
        and audio.pins_of(n)[1] == ["OutputDelegate", "then", "Stand", "Mood"]
    ]
    delegates = [
        n for n in audio.graph_nodes(editor)
        if n.get_class().get_name() == "K2Node_AddDelegate"
    ]
    if len(handlers) < 1 or len(delegates) < 4:
        audio.fail("mood handlers=%d delegates=%d" % (len(handlers), len(delegates)))

    wire_mood_bind(editor, delegates[3], handlers[0])
    wire_mood_bind(editor, delegates[-1], handlers[-1])

    mgr = None
    for node in audio.graph_nodes(editor):
        if node.get_name() == "K2Node_CallFunction_7":
            mgr = node
    if mgr is not None:
        audio.connect(audio.need(mgr, "ReturnValue", True), audio.self_pin(delegates[-1]))

    begin_get = None
    for node in audio.graph_nodes(editor):
        if node.get_name() == "K2Node_CallFunction_4":
            begin_get = node
    if begin_get is not None:
        audio.connect(audio.need(begin_get, "ReturnValue", True), audio.self_pin(delegates[3]))

    retry = audio.fn(bp, "BindCrowdWhenReady")
    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() != "K2Node_CallFunction":
            continue
        ins, outs = audio.pins_of(node)
        if ins == ["execute", "Object", "FunctionName", "Time", "bLooping", "bMaxOncePerFrame", "InitialStartDelay", "InitialStartDelayVariance"]:
            try:
                retry.remove_node(node)
                audio.log("removed stray timer %s" % node.get_name())
            except Exception as exc:
                audio.log("timer remove failed: %s" % exc)

    audio.compile_ok(bp, "delegate fix")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        patch()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise