"""Discard unsaved editor mutations and reload BP_AudioDirector from disk."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def main():
    path = "/Game/Audio/BP_AudioDirector"
    bp = unreal.load_asset(path)
    audio.log("status before %s" % bp.get_editor_property("status"))
    pkg = bp.get_outermost()
    try:
        unreal.get_editor_subsystem(unreal.AssetEditorSubsystem).close_all_editors_for_asset(bp)
    except Exception:
        pass
    mode = unreal.ReloadPackagesInteractionMode.ASSUME_POSITIVE
    try:
        ok = unreal.EditorLoadingAndSavingUtils.reload_packages([pkg], mode, False)
        audio.log("reload ASSUME_POSITIVE %s" % ok)
    except Exception as exc:
        audio.log("reload failed %s" % exc)
    bp = unreal.load_asset(path)
    audio.log("status after reload %s" % bp.get_editor_property("status"))
    audio.BEL.compile_blueprint(bp)
    audio.log("status after compile %s" % bp.get_editor_property("status"))


if __name__ == "__main__":
    main()