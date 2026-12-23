"""Finish the crowd-mood retry using the custom event already added."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def function_name_of(node):
    for meth in ("get_function_name", "GetFunctionName"):
        fn = getattr(node, meth, None)
        if fn is None:
            continue
        try:
            value = fn()
            audio.log("%s %s -> %s" % (node.get_name(), meth, value))
            if value:
                return str(value)
        except Exception as exc:
            audio.log("%s %s failed: %s" % (node.get_name(), meth, exc))
    return None


def finish():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    events = [
        node for node in audio.graph_nodes(editor)
        if node.get_class().get_name() == "K2Node_CustomEvent"
    ]
    named = []
    for node in events:
        _, outs = audio.pins_of(node)
        found = function_name_of(node)
        audio.log("event %s outs %s name %s" % (node.get_name(), outs, found))
        if found and "Stand" not in outs and "Mood" not in outs:
            named.append(found)
    candidates = ["CustomEvent_3", "CustomEvent_4"]
    retry = audio.fn(bp, "BindCrowdWhenReady")
    mark = None
    for node in audio.graph_nodes(retry):
        if node.get_class().get_name() != "K2Node_VariableSet":
            continue
        ins, _outs = audio.pins_of(node)
        audio.log("setter %s pins %s" % (node.get_name(), ins))
        if "bCrowdMoodBound" in ins:
            mark = node
    if mark is None:
        audio.fail("retry function has no bound flag")
    call_bind = None
    for event_name in candidates:
        for path in (event_name, "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:%s" % event_name):
            node = retry.add_call_function_node(path)
            if not node:
                continue
            ins, _outs = audio.pins_of(node)
            extra = [name for name in ins if name not in ("execute", "self", "Self")]
            audio.log("candidate %s pins %s" % (path, ins))
            if extra:
                removed = False
                for remover in ("destroy_node", "remove_node", "delete_node"):
                    fn = getattr(node, remover, None) or getattr(retry, remover, None)
                    if fn is None:
                        continue
                    try:
                        fn()
                        removed = True
                        audio.log("removed %s with %s" % (path, remover))
                        break
                    except Exception as exc:
                        audio.log("remove %s failed: %s" % (remover, exc))
                if not removed:
                    audio.log("left unconnected wrong call %s" % path)
                continue
            call_bind = node
            audio.log("retry calls %s" % path)
            break
        if call_bind:
            break
    if call_bind is None:
        audio.fail("could not call the crowd retry event")
    audio.connect_self(retry, call_bind)
    audio.connect(audio.then_pin(mark), audio.exec_pin(call_bind))

    getter = None
    delegates = []
    for node in audio.graph_nodes(editor):
        kind = node.get_class().get_name()
        ins, _outs = audio.pins_of(node)
        if kind == "K2Node_CallFunction" and "ActorClass" in ins and getter is None:
            getter = node
        if kind == "K2Node_AddDelegate":
            delegates.append(node)
    # The original mood bind is the first crowd-mood delegate. The late bind was added after it.
    mood_bind = delegates[3] if len(delegates) >= 5 else delegates[-1]
    audio.log("delegate count %d" % len(delegates))
    audio.BPL.break_pin_links(audio.then_pin(getter))
    valid = audio.call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    audio.connect(audio.need(getter, "ReturnValue", True), audio.need(valid, "Object"))
    gate = audio.branch(editor, audio.then_pin(getter), audio.need(valid, "ReturnValue", True))
    mark_now = audio.setter(editor, "bCrowdMoodBound")
    audio.connect(audio.then_pin(gate), audio.exec_pin(mark_now))
    audio.lit(mark_now, "bCrowdMoodBound", "true")
    audio.connect(audio.then_pin(mark_now), audio.exec_pin(mood_bind))
    start_retry = editor.add_call_function_node(
        "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:BindCrowdWhenReady"
    ) or editor.add_call_function_node("BindCrowdWhenReady")
    if start_retry is None:
        audio.fail("BeginPlay could not call BindCrowdWhenReady")
    audio.connect_self(editor, start_retry)
    audio.connect(audio.BEL.find_else_pin(gate), audio.exec_pin(start_retry))
    audio.compile_ok(bp, "crowd bind retry")
    audio.log("saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(bp))


if __name__ == "__main__":
    try:
        finish()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise
