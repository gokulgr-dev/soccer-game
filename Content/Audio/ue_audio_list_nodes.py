import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def dump_bp(label, bp):
    for graph_name in ("EventGraph", "BindCrowdWhenReady"):
        if graph_name == "EventGraph":
            graph = audio.BEL.find_event_graph(bp)
        else:
            graph = audio.BEL.find_graph(bp, graph_name)
        if not graph:
            continue
        editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
        audio.log("== %s %s ==" % (label, graph_name))
        for node in audio.graph_nodes(editor):
            cls = node.get_class().get_name()
            if "Delegate" in cls or "Bind" in cls or "Crowd" in str(node.get_name()) or "Mood" in cls:
                audio.log("%s %s %s" % (node.get_name(), cls, audio.pins_of(node)))


def main():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    dump_bp("director", bp)


if __name__ == "__main__":
    main()