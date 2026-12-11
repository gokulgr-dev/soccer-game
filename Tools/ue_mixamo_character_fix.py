"""Make every part of BP_Cat_MH1 and BP_Duck_MH follow the animated Body (SEN-98).

Both blueprints animate only their Body. The Face has no AnimBP and is not a leader-pose follower, so any clip
leaves the face (and on the Duck, the white face mesh poking out of the coat collar) in its rest pose. The Cat's
face fur is rigged to the Cat's own Advanced Skeleton bones (Root_M, ...), so it can't follow by bone name either.

Fix, idempotent:
  - Face: AnimClass = the MetaHuman face AnimBP (Copy Pose From Mesh, attached parent), as stock MetaHumans do.
    The Duck's face uses the project copy of Face_Archetype_Skeleton, so it is marked compatible with the plugin one.
  - Cat Face_Fur / Face_Fur_Dark: re-parented under a HeadAnchor that sits exactly on the Body's head bone (it hangs
    under the hat, Cat_Cap, which is on the head socket, with the hat's offset cancelled), offset so the rest pose is
    unchanged. The fur then moves rigidly with the head, like the hat. Rerun this after moving the hat.
  - Duck coat (Cloth2_Ai): base colour is Lerp(texture, white, Fresnel), a rim sheen. Raised arms turn the coat's
    side panels edge-on, so they went pure white at the armpits ("body poking through the coat"). The rim now
    blends to a brightened coat colour instead of white, which keeps the sheen.

Run headless:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_mixamo_character_fix.py
"""
import os
import stat

import unreal

FACE_ABP = "/MetaHumanCharacter/Face/ABP_Face"
PROJECT_FACE_SKEL = "/Game/MetaHumans/Common/Face/Face_Archetype_Skeleton"
BPS = {
    "/Game/MetaHumans/Cat_MH1/BP_Cat_MH1": {"head_fur": ["Face_Fur", "Face_Fur_Dark"], "socket_template": "Cat_Cap"},
    "/Game/MetaHumans/Duck_MH/BP_Duck_MH": {"clear_overrides": ["Cloths"]},
}
COAT_MAT = "/Game/Duck_Mdl/Cloths/Cloth2_Ai"
RIM_BRIGHTEN = 1.35  # rim sheen = coat colour x this, instead of pure white
MEL = unreal.MaterialEditingLibrary
SUB =unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
LIB = unreal.SubobjectDataBlueprintFunctionLibrary
MATH = unreal.MathLibrary


def save(asset, path):
    """Save, clearing the read-only flag Git LFS sets on committed lockable files (a read-only file fails to save)."""
    f = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), path[len("/Game/"):] + ".uasset")
    if os.path.exists(f):
        os.chmod(f, os.stat(f).st_mode | stat.S_IWRITE)
    assert unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), "save failed: " + path


def nodes(bp):
    """Variable name -> (handle, template component)."""
    out = {}
    for h in SUB.k2_gather_subobject_data_for_blueprint(bp):
        d = SUB.k2_find_subobject_data_from_handle(h)
        if LIB.is_component(d):
            out[str(LIB.get_variable_name(d))] = (h, LIB.get_object(d))
    return out


def rel(c):
    return unreal.Transform(c.get_editor_property("relative_location"), c.get_editor_property("relative_rotation"),
                            c.get_editor_property("relative_scale3d"))


def set_rel(c, t):
    c.set_editor_property("relative_location", t.translation)
    c.set_editor_property("relative_rotation", t.rotation.rotator())
    c.set_editor_property("relative_scale3d", t.scale3d)


def head_ref_pose(mesh):
    """Head bone in Body component space at the mesh's own rest pose (a fresh, unanimated component)."""
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    a = eas.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
    a.skeletal_mesh_component.set_skinned_asset_and_update(mesh)
    t = a.skeletal_mesh_component.get_socket_transform("head", unreal.RelativeTransformSpace.RTS_COMPONENT)
    a.destroy_actor()
    return t


def anchor_head_fur(bp, n, fur_names, socket_template):
    # Python can't set an attach socket, so hang HeadAnchor under a component already on Body's head socket (the hat)
    # and cancel the hat's offset. Exact while the hat's rotation is axis-aligned with its (non-uniform) scale.
    cap_handle, cap = n[socket_template]
    if "HeadAnchor" not in n:
        new = SUB.duplicate_subobjects(cap_handle, [cap_handle], bp)
        SUB.rename_subobject(list(new)[0], "HeadAnchor")  # class change to SceneComponent is refused; an empty mesh slot is inert
        n = nodes(bp)
    anchor_handle, anchor = n["HeadAnchor"]
    anchor.set_editor_property("static_mesh", None)
    anchor.set_editor_property("override_materials", [])
    anchor.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    SUB.attach_subobject(cap_handle, anchor_handle)
    cap_rel = rel(cap)
    unreal.log("CHARFIX %s rel rot=%s scale=%s" % (socket_template, cap_rel.rotation.rotator(), cap_rel.scale3d))
    inv = MATH.invert_transform(cap_rel)
    # invert_transform is approximate for rotated non-uniform scale; solve the translation exactly (hat applies S, R, T).
    local = cap_rel.rotation.unrotate_vector(cap_rel.translation * -1.0)
    s = cap_rel.scale3d
    inv.translation = unreal.Vector(local.x / s.x, local.y / s.y, local.z / s.z)
    set_rel(anchor, inv)
    head = head_ref_pose(n["Body"][1].get_editor_property("skeletal_mesh_asset"))
    unreal.log("CHARFIX head rest pose (Body space): %s" % head.translation)
    for name in fur_names:
        h, c = n[name]
        parent = LIB.get_object(SUB.k2_find_subobject_data_from_handle(LIB.get_parent_handle(SUB.k2_find_subobject_data_from_handle(h))))
        if parent == anchor:
            continue  # already done
        # Old parent (Face) sits at identity in Body space, so the fur's relative transform is already in Body space.
        body_space = rel(c)
        assert SUB.attach_subobject(n["HeadAnchor"][0], h), "attach %s failed" % name
        set_rel(c, MATH.compose_transforms(body_space, MATH.invert_transform(head)))
        unreal.log("CHARFIX %s -> HeadAnchor (head socket)" % name)


def soften_coat_rim():
    mat = unreal.load_asset(COAT_MAT)
    lerp = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_BASE_COLOR)
    assert isinstance(lerp, unreal.MaterialExpressionLinearInterpolate), "coat graph changed: %s" % lerp
    tex, rim, _alpha = list(MEL.get_inputs_for_material_expression(mat, lerp))
    if rim:
        return  # already done
    brighter = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, -600, 200)
    brighter.set_editor_property("const_b", RIM_BRIGHTEN)
    assert MEL.connect_material_expressions(tex, "RGB", brighter, "A"), "connect texture failed"
    assert MEL.connect_material_expressions(brighter, "", lerp, "B"), "connect lerp B failed"
    MEL.recompile_material(mat)
    save(mat, COAT_MAT)
    unreal.log("CHARFIX %s rim = coat colour x %.2f" % (COAT_MAT, RIM_BRIGHTEN))


def main():
    soften_coat_rim()
    face_abp = unreal.load_asset(FACE_ABP)
    plugin_skel = face_abp.get_editor_property("target_skeleton")
    project_skel = unreal.load_asset(PROJECT_FACE_SKEL)
    if plugin_skel.get_path_name() not in [s.get_path_name() for s in project_skel.get_editor_property("compatible_skeletons") if s]:
        project_skel.modify()
        project_skel.add_compatible_skeleton(plugin_skel)
        save(project_skel, PROJECT_FACE_SKEL)
        unreal.log("CHARFIX %s compatible with %s" % (PROJECT_FACE_SKEL, plugin_skel.get_path_name()))

    for path, cfg in BPS.items():
        bp = unreal.load_asset(path)
        n = nodes(bp)
        face = n["Face"][1]
        face.set_editor_property("anim_class", face_abp.generated_class())
        face.set_editor_property("animation_mode", unreal.AnimationMode.ANIMATION_BLUEPRINT)
        if cfg.get("head_fur"):
            anchor_head_fur(bp, n, cfg["head_fur"], cfg["socket_template"])
        for comp_name in cfg.get("clear_overrides", []):  # drop empty override slots left by an earlier version
            comp = n[comp_name][1]
            if not any(comp.get_editor_property("override_materials")):
                comp.set_editor_property("override_materials", [])
        unreal.BlueprintEditorLibrary.compile_blueprint(bp)
        save(bp, path)
        unreal.log("CHARFIX saved %s" % path)


main()
