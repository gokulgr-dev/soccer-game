import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def main():
    path = "/Game/Audio/BP_AudioDirector"
    bp = unreal.load_asset(path)
    pkg = bp.get_outermost().get_name()
    for mode in (
        getattr(unreal, "ReloadPackagesInteractionMode", None),
    ):
        pass
    try:
        ok = unreal.EditorLoadingAndSavingUtils.reload_packages(
            [pkg],
            unreal.ReloadPackagesInteractionMode.RELOAD_FILES_FROM_DISK,
            True,
        )
        audio.log("reload_packages %s -> %s" % (pkg, ok))
    except Exception as exc:
        audio.log("reload_packages failed: %s" % exc)
        try:
            ok = unreal.EditorLoadingAndSavingUtils.reload_packages([pkg], False)
            audio.log("reload_packages legacy %s" % ok)
        except Exception as exc2:
            audio.log("legacy reload failed: %s" % exc2)
    bp = unreal.load_asset(path)
    audio.compile_ok(bp, "post disk reload")


if __name__ == "__main__":
    main()