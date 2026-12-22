import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def main():
    graph = audio.BEL.find_event_graph(unreal.load_asset("/Game/Audio/BP_AudioDirector"))
    ed = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    audio.log([m for m in dir(ed) if not m.startswith("_")])


if __name__ == "__main__":
    main()