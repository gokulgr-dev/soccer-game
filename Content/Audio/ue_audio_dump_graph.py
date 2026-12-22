"""Dump BP_AudioDirector graphs for crowd-bind debugging."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def dump_editor(label, editor):
    audio.log("=== %s ===" % label)
    for node in audio.graph_nodes(editor):
        kind = node.get_class().get_name()
        ins, outs = audio.pins_of(node)
        extra = ""
        if kind == "K2Node_CustomEvent":
            try:
                extra = " name=%s" % node.get_editor_property("CustomFunctionName")
            except Exception:
                pass
        if kind == "K2Node_CallFunction":
            try:
                extra = " func=%s" % node.get_editor_property("FunctionReference")
            except Exception:
                pass
        if kind == "K2Node_VariableSet":
            for name in ins:
                if name not in ("execute", "then", "self"):
                    extra = " set=%s" % name
        audio.log("%s %s in=%s out=%s%s" % (node.get_name(), kind, ins, outs, extra))


def main():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    graph = audio.BEL.find_event_graph(bp)
    dump_editor("EventGraph", unreal.BlueprintGraphEditor.get_graph_editor(graph))
    retry = audio.BEL.find_graph(bp, "BindCrowdWhenReady")
    if retry:
        dump_editor("BindCrowdWhenReady", unreal.BlueprintGraphEditor.get_graph_editor(retry))
    audio.BEL.compile_blueprint(bp)
    msgs = []
    try:
        msgs = list(unreal.BlueprintEditorLibrary.get_compiler_messages(bp))
    except Exception as exc:
        audio.log("compiler messages unavailable: %s" % exc)
    for msg in msgs:
        audio.log("COMPILE: %s" % msg)


if __name__ == "__main__":
    try:
        main()
    except Exception:
        audio.log(audio.traceback.format_exc())
        raise