"""Pictures of the crowd fan in Blender's Workbench, to judge a pose or a motion by eye before it goes into the game."""
import math

import bpy
import numpy as np

from crowd_rig import deform


class Stage:
    def __init__(self, fan, faces, uvs, idx, wgt, src, size=(300, 380)):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        self.fan, self.idx, self.wgt = fan, idx, wgt
        me = bpy.data.meshes.new("Fan")
        me.from_pydata(fan.tolist(), [], [list(f) for f in faces])
        layer = me.uv_layers.new(name="UV")
        layer.data.foreach_set("uv", np.asarray(uvs, dtype=np.float32).ravel())
        for p in me.polygons:
            p.use_smooth = True
        mat = bpy.data.materials.new("Fan")
        mat.use_nodes = True
        tex = mat.node_tree.nodes.new("ShaderNodeTexImage")
        tex.image = bpy.data.images.load(src + "/T_DudeFan_Color.png")
        mat.node_tree.nodes.active = tex
        me.materials.append(mat)
        self.me = me
        self.ob = bpy.data.objects.new("Fan", me)
        sc = bpy.context.scene
        sc.collection.objects.link(self.ob)
        sc.render.engine = "BLENDER_WORKBENCH"
        sh = sc.display.shading
        sh.light, sh.color_type, sh.show_cavity, sh.show_shadows = "STUDIO", "TEXTURE", True, True
        sc.render.resolution_x, sc.render.resolution_y = size
        sc.render.image_settings.file_format = "PNG"
        self.cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam"))
        sc.collection.objects.link(self.cam)
        sc.camera = self.cam
        self.size = size

    def box(self, lo, hi):
        lo, hi = np.array(lo, float), np.array(hi, float)
        bpy.ops.mesh.primitive_cube_add(size=1, location=tuple((lo + hi) / 2))
        o = bpy.context.object
        o.scale = tuple(hi - lo)
        return o

    def view(self, yaw, target=(0, 0, 0.85), dist=4.2, pitch=8.0, lens=50):
        y, p = math.radians(yaw), math.radians(pitch)
        d = np.array([math.sin(y) * math.cos(p), -math.cos(y) * math.cos(p), math.sin(p)]) * dist
        self.cam.location = tuple(np.array(target) + d)
        self.cam.rotation_euler = (math.radians(90) - p, 0, y)
        self.cam.data.lens = lens

    def shot(self, q, t, tmp):
        self.me.vertices.foreach_set("co", deform(self.fan, self.idx, self.wgt, q, t).astype(np.float32).ravel())
        self.me.update()
        bpy.context.scene.render.filepath = tmp
        bpy.ops.render.render(write_still=True)
        im = bpy.data.images.load(tmp, check_existing=False)
        px = np.empty(self.size[0] * self.size[1] * 4, dtype=np.float32)
        im.pixels.foreach_get(px)
        bpy.data.images.remove(im)
        return px.reshape(self.size[1], self.size[0], 4)

    @staticmethod
    def sheet(rows, path):
        px = np.concatenate([np.concatenate(r, axis=1) for r in rows[::-1]], axis=0)
        px[..., 3] = 1
        im = bpy.data.images.new("sheet", px.shape[1], px.shape[0])
        im.pixels.foreach_set(px.astype(np.float32).ravel())
        im.filepath_raw, im.file_format = path, "PNG"
        im.save()
        bpy.data.images.remove(im)
