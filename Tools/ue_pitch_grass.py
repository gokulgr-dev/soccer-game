"""P3: put the stadium grass texture on the pitch and mute the stripe colours.

Run inside the full Unreal Editor (see ue_match_textures.py). Report: Saved/P3PitchReport.txt (BUILD_OK).
Rebuilds M_Pitch in place (MI_Pitch and the level keep their references). T_Pitch_Albedo is unchanged: its
white lines are kept, its two stripe greens are turned into a gentle mow-stripe brightness and the grass
texture supplies the colour and grain.
"""
import os
import sys
import traceback

import unreal

sys.path.insert(0, os.path.join(unreal.Paths.project_dir(), "Tools"))
import ue_match_textures as m  # helpers only: its main() is behind __main__

m.REPORT_PATH = os.path.join(unreal.Paths.project_saved_dir(), "P3PitchReport.txt")
MEL = m.MEL
PITCH_LEN, PITCH_WID = 6200.0, 3900.0
STRIPE_LOW, STRIPE_HIGH = 0.85, 1.0   # mow stripe brightness, was a 1.8x contrast
GRASS_GAIN = 2.2                      # grass albedo is dark (it is the lawn outside); the pitch is a bit lighter
TILE_BIG, TILE_SMALL = 700.0, 170.0   # cm; two scales so the tiling does not show


def vec2(mat, x, y):
    expr = m.node(mat, unreal.MaterialExpressionConstant2Vector)
    m.setp(expr, "r", x)
    m.setp(expr, "g", y)
    return expr


def world_uv(mat, tile):
    world = m.node(mat, unreal.MaterialExpressionWorldPosition)
    return m.binary(mat, unreal.MaterialExpressionDivide, m.mask(mat, world, "rg"), m.const(mat, tile))


def build():
    albedo = unreal.EditorAssetLibrary.load_asset("/Game/Environments/Pitch/T_Pitch_Albedo")
    grass = unreal.EditorAssetLibrary.load_asset(m.TEX_DIR + "/T_Grass_Albedo")
    if not albedo or not grass:
        m.fail("T_Pitch_Albedo or T_Grass_Albedo missing")
    mat = m.reset_material("/Game/Environments/Pitch/M_Pitch")

    # the painted pitch (lines and stripes), same world-to-UV mapping as before
    world = m.node(mat, unreal.MaterialExpressionWorldPosition)
    shifted = m.binary(mat, unreal.MaterialExpressionAdd, m.mask(mat, world, "rg"), vec2(mat, PITCH_LEN * 0.5, PITCH_WID * 0.5))
    uv = m.binary(mat, unreal.MaterialExpressionDivide, shifted, vec2(mat, PITCH_LEN, PITCH_WID))
    painted = m.sample(mat, albedo, uv)

    # lines: white paint has a high red channel, the green stripes do not
    red = m.mask(mat, painted, "r")
    line = m.node(mat, unreal.MaterialExpressionSaturate)
    m.connect(m.binary(mat, unreal.MaterialExpressionMultiply, m.binary(mat, unreal.MaterialExpressionSubtract, red, m.const(mat, 0.06)), m.const(mat, 4.0)), line, "Input")

    # stripes: the painted green channel (0.107 dark, 0.195 light in linear) becomes a mild brightness step
    green = m.mask(mat, painted, "g")
    t = m.node(mat, unreal.MaterialExpressionSaturate)
    m.connect(m.binary(mat, unreal.MaterialExpressionDivide, m.binary(mat, unreal.MaterialExpressionSubtract, green, m.const(mat, 0.107)), m.const(mat, 0.088)), t, "Input")
    stripe = m.node(mat, unreal.MaterialExpressionLinearInterpolate)
    m.connect(m.const(mat, STRIPE_LOW), stripe, "A")
    m.connect(m.const(mat, STRIPE_HIGH), stripe, "B")
    m.connect(t, stripe, "Alpha")

    # stadium grass at two scales, averaged
    big = m.sample(mat, grass, world_uv(mat, TILE_BIG))
    small = m.sample(mat, grass, world_uv(mat, TILE_SMALL))
    blend = m.node(mat, unreal.MaterialExpressionLinearInterpolate)
    m.connect(big, blend, "A")
    m.connect(small, blend, "B")
    m.connect(m.const(mat, 0.5), blend, "Alpha")
    lawn = m.binary(mat, unreal.MaterialExpressionMultiply, m.binary(mat, unreal.MaterialExpressionMultiply, blend, stripe), m.const(mat, GRASS_GAIN))

    final = m.node(mat, unreal.MaterialExpressionLinearInterpolate)
    m.connect(lawn, final, "A")
    m.connect(m.binary(mat, unreal.MaterialExpressionMultiply, painted, m.const(mat, 0.92)), final, "B")
    m.connect(line, final, "Alpha")
    m.prop(final, unreal.MaterialProperty.MP_BASE_COLOR)
    m.prop(m.const(mat, 0.85), unreal.MaterialProperty.MP_ROUGHNESS)
    m.prop(m.const(mat, 0.1), unreal.MaterialProperty.MP_SPECULAR)
    MEL.recompile_material(mat)
    MEL.layout_material_expressions(mat)
    if len(MEL.get_used_textures(mat)) < 2:
        m.fail("M_Pitch lost a texture")
    if not unreal.EditorAssetLibrary.save_asset("/Game/Environments/Pitch/M_Pitch", only_if_is_dirty=False):
        m.fail("save failed (git lfs lock Content/Environments/Pitch/M_Pitch.uasset)")
    m.log("BUILD_OK")


if __name__ == "__main__":
    try:
        build()
    except Exception:
        m.log(traceback.format_exc())
    if os.environ.get("P3_QUIT") == "1":
        unreal.SystemLibrary.execute_console_command(unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world(), "QUIT_EDITOR")
