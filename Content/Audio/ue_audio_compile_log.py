import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def main():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    audio.log("status before %s" % bp.get_editor_property("status"))
    audio.BEL.compile_blueprint(bp)
    audio.log("status after %s" % bp.get_editor_property("status"))
    for name in dir(unreal.BlueprintEditorLibrary):
        if "compil" in name.lower() or "message" in name.lower():
            audio.log("BEL method %s" % name)
    for name in dir(unreal.KismetEditorUtilities):
        if "compil" in name.lower() or "error" in name.lower():
            audio.log("KEU method %s" % name)
    try:
        fn = getattr(unreal.KismetEditorUtilities, "get_blueprint_compile_messages", None)
        if fn:
            for msg in fn(bp):
                audio.log("MSG %s" % msg)
    except Exception as exc:
        audio.log("messages failed: %s" % exc)


if __name__ == "__main__":
    main()