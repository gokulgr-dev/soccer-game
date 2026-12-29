"""SEN-202: broadcast pitch — grass grain, mow stripes, wear, low-angle depth and footprint decals.

Run inside the full Unreal Editor (see ue_match_textures.py). Report: Saved/P3PitchReport.txt (BUILD_OK).
Rebuilds M_Pitch and M_Footprint in place. T_Pitch_Albedo is unchanged.
"""
import os
import sys
import traceback

import unreal

sys.path.insert(0, os.path.join(unreal.Paths.project_dir(), "Tools"))
import ue_match_textures as m

m.REPORT_PATH = os.path.join(unreal.Paths.project_saved_dir(), "P3PitchReport.txt")
MEL = m.MEL
PITCH_DIR = "/Game/Environments/Pitch"
PITCH_LEN, PITCH_WID = 6200.0, 3900.0
STRIPE_LOW, STRIPE_HIGH = 0.82, 1.02
GRASS_GAIN = 2.25
TILE_BIG, TILE_SMALL = 700.0, 170.0
DETAIL_DIST = 1800.0


def vec2(mat, x, y):
    expr = m.node(mat, unreal.MaterialExpressionConstant2Vector)
    m.setp(expr, "r", x)
    m.setp(expr, "g", y)
    return expr


def world_uv(mat, tile):
    world = m.node(mat, unreal.MaterialExpressionWorldPosition)
    return m.binary(mat, unreal.MaterialExpressionDivide, m.mask(mat, world, "rg"), m.const(mat, tile))


def wear_mask(mat, world_xy):
    """Centre circle, penalty boxes and touchlines read a little trampled."""
    wx = m.mask(mat, world_xy, "r")
    wy = m.mask(mat, world_xy, "g")
    rad_sq = m.binary(mat, unreal.MaterialExpressionDotProduct, world_xy, world_xy)
    dist = m.node(mat, unreal.MaterialExpressionSquareRoot)
    m.connect(rad_sq, dist, "Input")
    centre = m.node(mat, unreal.MaterialExpressionSaturate)
    m.connect(m.binary(mat, unreal.MaterialExpressionMultiply, m.binary(mat, unreal.MaterialExpressionSubtract, m.const(mat, 1050.0), dist), m.const(mat, 0.02)), centre, "Input")
    half_len = PITCH_LEN * 0.5
    box_x = m.node(mat, unreal.MaterialExpressionSaturate)
    m.connect(m.binary(mat, unreal.MaterialExpressionMultiply, m.binary(mat, unreal.MaterialExpressionSubtract, wx, m.const(mat, half_len - 1100.0)), m.const(mat, 0.003)), box_x, "Input")
    touch = m.node(mat, unreal.MaterialExpressionSaturate)
    m.connect(m.binary(mat, unreal.MaterialExpressionMultiply, m.binary(mat, unreal.MaterialExpressionSubtract, wy, m.const(mat, PITCH_WID * 0.5 - 320.0)), m.const(mat, 0.004)), touch, "Input")
    wear = m.node(mat, unreal.MaterialExpressionSaturate)
    m.connect(m.binary(mat, unreal.MaterialExpressionAdd, centre, m.binary(mat, unreal.MaterialExpressionAdd, box_x, touch)), wear, "Input")
    dark = m.node(mat, unreal.MaterialExpressionLinearInterpolate)
    m.connect(m.const(mat, 1.0), dark, "A")
    m.connect(m.const(mat, 0.9), dark, "B")
    m.connect(wear, dark, "Alpha")
    return dark


def near_camera_boost(mat, color_expr):
    """Extra grass micro-contrast close to the lens (reads as depth at low angles)."""
    world = m.node(mat, unreal.MaterialExpressionWorldPosition)
    cam = m.node(mat, unreal.MaterialExpressionCameraPositionWS)
    dist = m.binary(mat, unreal.MaterialExpressionDistance, cam, world)
    near = m.node(mat, unreal.MaterialExpressionSaturate)
    m.connect(m.binary(mat, unreal.MaterialExpressionMultiply, m.binary(mat, unreal.MaterialExpressionSubtract, m.const(mat, DETAIL_DIST), dist), m.const(mat, 0.0015)), near, "Input")
    boosted = m.binary(mat, unreal.MaterialExpressionMultiply, color_expr, m.binary(mat, unreal.MaterialExpressionAdd, m.const(mat, 1.0), m.binary(mat, unreal.MaterialExpressionMultiply, near, m.const(mat, 0.12))))
    rough_near = m.node(mat, unreal.MaterialExpressionLinearInterpolate)
    m.connect(m.const(mat, 0.85), rough_near, "A")
    m.connect(m.const(mat, 0.72), rough_near, "B")
    m.connect(near, rough_near, "Alpha")
    return boosted, rough_near


def build_pitch():
    albedo = unreal.EditorAssetLibrary.load_asset(PITCH_DIR + "/T_Pitch_Albedo")
    grass = unreal.EditorAssetLibrary.load_asset(m.TEX_DIR + "/T_Grass_Albedo")
    if not albedo or not grass:
        m.fail("T_Pitch_Albedo or T_Grass_Albedo missing")
    mat = m.reset_material(PITCH_DIR + "/M_Pitch")

    world = m.node(mat, unreal.MaterialExpressionWorldPosition)
    shifted = m.binary(mat, unreal.MaterialExpressionAdd, m.mask(mat, world, "rg"), vec2(mat, PITCH_LEN * 0.5, PITCH_WID * 0.5))
    uv = m.binary(mat, unreal.MaterialExpressionDivide, shifted, vec2(mat, PITCH_LEN, PITCH_WID))
    painted = m.sample(mat, albedo, uv)

    red = m.mask(mat, painted, "r")
    line = m.node(mat, unreal.MaterialExpressionSaturate)
    m.connect(m.binary(mat, unreal.MaterialExpressionMultiply, m.binary(mat, unreal.MaterialExpressionSubtract, red, m.const(mat, 0.06)), m.const(mat, 4.0)), line, "Input")

    green = m.mask(mat, painted, "g")
    t = m.node(mat, unreal.MaterialExpressionSaturate)
    m.connect(m.binary(mat, unreal.MaterialExpressionDivide, m.binary(mat, unreal.MaterialExpressionSubtract, green, m.const(mat, 0.107)), m.const(mat, 0.088)), t, "Input")
    stripe = m.node(mat, unreal.MaterialExpressionLinearInterpolate)
    m.connect(m.const(mat, STRIPE_LOW), stripe, "A")
    m.connect(m.const(mat, STRIPE_HIGH), stripe, "B")
    m.connect(t, stripe, "Alpha")

    big = m.sample(mat, grass, world_uv(mat, TILE_BIG))
    small = m.sample(mat, grass, world_uv(mat, TILE_SMALL))
    blend = m.node(mat, unreal.MaterialExpressionLinearInterpolate)
    m.connect(big, blend, "A")
    m.connect(small, blend, "B")
    m.connect(m.const(mat, 0.5), blend, "Alpha")
    lawn = m.binary(mat, unreal.MaterialExpressionMultiply, m.binary(mat, unreal.MaterialExpressionMultiply, blend, stripe), m.const(mat, GRASS_GAIN))
    lawn = m.binary(mat, unreal.MaterialExpressionMultiply, lawn, wear_mask(mat, m.mask(mat, world, "rg")))

    final = m.node(mat, unreal.MaterialExpressionLinearInterpolate)
    m.connect(lawn, final, "A")
    m.connect(m.binary(mat, unreal.MaterialExpressionMultiply, painted, m.const(mat, 0.92)), final, "B")
    m.connect(line, final, "Alpha")
    base_color, rough = near_camera_boost(mat, final)
    m.prop(base_color, unreal.MaterialProperty.MP_BASE_COLOR)
    m.prop(rough, unreal.MaterialProperty.MP_ROUGHNESS)
    m.prop(m.const(mat, 0.1), unreal.MaterialProperty.MP_SPECULAR)
    MEL.recompile_material(mat)
    MEL.layout_material_expressions(mat)
    used = MEL.get_used_textures(mat)
    m.log("M_Pitch uses %d textures" % len(used))
    if len(used) < 2:
        m.fail("M_Pitch lost a texture (expected pitch albedo + grass)")
    if not unreal.EditorAssetLibrary.save_asset(PITCH_DIR + "/M_Pitch", only_if_is_dirty=False):
        m.fail("save failed (git lfs lock Content/Environments/Pitch/M_Pitch.uasset)")


def build_footprint():
    mat = m.reset_material(PITCH_DIR + "/M_Footprint")
    setp = m.setp
    setp(mat, "material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    setp(mat, "blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    for mode_name in ("DBM_DBuffer_ColorNormalRoughness", "DBM_DBuffer_ColorNormal", "DBM_Translucent"):
        try:
            setp(mat, "decal_blend_mode", getattr(unreal.DecalBlendMode, mode_name))
            break
        except Exception:
            pass
    coords = m.node(mat, unreal.MaterialExpressionTextureCoordinate)
    center = m.node(mat, unreal.MaterialExpressionConstant3Vector)
    setp(center, "constant", unreal.LinearColor(0.5, 0.5, 0.0, 1.0))
    pos = m.node(mat, unreal.MaterialExpressionAppendVector)
    m.connect(m.mask(mat, coords, "rg"), pos, "A")
    m.connect(m.const(mat, 0.0), pos, "B")
    radial = m.node(mat, unreal.MaterialExpressionSphereMask)
    m.connect(pos, radial, "A")
    m.connect(center, radial, "B")
    m.connect(m.const(mat, 0.42), radial, "Radius")
    m.connect(m.const(mat, 0.55), radial, "Hardness")
    tint = m.node(mat, unreal.MaterialExpressionConstant3Vector)
    setp(tint, "constant", unreal.LinearColor(0.04, 0.12, 0.03, 1.0))
    color = m.binary(mat, unreal.MaterialExpressionMultiply, tint, radial)
    m.prop(color, unreal.MaterialProperty.MP_BASE_COLOR)
    m.prop(m.binary(mat, unreal.MaterialExpressionMultiply, radial, m.const(mat, 0.85)), unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(PITCH_DIR + "/M_Footprint", only_if_is_dirty=False)


def build():
    build_pitch()
    build_footprint()
    m.log("BUILD_OK")


if __name__ == "__main__":
    try:
        build()
    except Exception:
        m.log(traceback.format_exc())
    if os.environ.get("P3_QUIT") == "1":
        unreal.SystemLibrary.execute_console_command(unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world(), "QUIT_EDITOR")