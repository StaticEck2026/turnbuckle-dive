"""blend.py OUTDIR [name...]: each wrestler as a Blender file (polygons and armature), a .glb, and pictures.
Needs Blender's Python module: pip install bpy"""
import math
import sys
from pathlib import Path
import bpy
import numpy as np
from mathutils import Matrix, Vector
import wrestlers
from rig import B, BONES, Body, CH, CI, OFFSET, PARENT

OUT = Path(sys.argv[1]).resolve()
OUT.mkdir(parents=True, exist_ok=True)
C = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0.]])     # the game's axes to Blender's
U = 1 / 256.
MC = Matrix(C.tolist())


def bv(p):
    return Vector((C @ np.asarray(p, float) * U).tolist())


def rest():
    P = [np.zeros(3)] * 13
    for b in range(1, 13):
        P[b] = P[PARENT[b]] + OFFSET[b]
    return P


def low(o, m):
    """every face is flat and has one colour, by a material for each colour"""
    me = bpy.data.meshes.new(o["name"] + "_ps1")
    me.from_pydata([bv(p) for p in m.v], [], [q for q in m.q])
    cols = sorted(set(m.col))
    for c in cols:
        a = bpy.data.materials.new("%s_%02x%02x%02x" % (o["name"], *c))
        lin = [((v / 255 + .055) / 1.055) ** 2.4 if v > 10 else v / 255 / 12.92 for v in c]
        a.diffuse_color = (*lin, 1)
        a.use_nodes = True
        n = a.node_tree.nodes
        n.clear()
        d, t = n.new("ShaderNodeBsdfDiffuse"), n.new("ShaderNodeOutputMaterial")
        d.inputs[0].default_value = (*lin, 1)
        a.node_tree.links.new(d.outputs[0], t.inputs[0])
        me.materials.append(a)
    for poly, c in zip(me.polygons, m.col):
        poly.material_index = cols.index(c)
    me.shade_flat()
    ob = bpy.data.objects.new(me.name, me)
    for b in BONES:
        g = ob.vertex_groups.new(name=b)
        g.add([i for i, x in enumerate(m.bone) if x == b], 1, "REPLACE")
    return ob


def rig(o, col):
    a = bpy.data.armatures.new(o["name"] + "_rig")
    ob = bpy.data.objects.new(a.name, a)
    col.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.object.mode_set(mode="EDIT")
    P = rest()
    for i, n in enumerate(BONES):
        e = a.edit_bones.new(n)
        e.head = bv(P[i])
        kids = [k for k in range(13) if PARENT[k] == i]
        e.tail = bv(P[kids[0]]) if kids and np.linalg.norm(P[kids[0]] - P[i]) > 5 else bv(P[i] + np.array({"head": (0, 90, 0)}.get(n, (0, -20, 0) if "arm" in n else (0, -12, 40)), float))
        if PARENT[i] >= 0:
            e.parent = a.edit_bones[BONES[PARENT[i]]]
    bpy.ops.object.mode_set(mode="OBJECT")
    ob.show_in_front = True
    a.display_type = "STICK"
    return ob


def pose(ob, body):
    for i, n in enumerate(BONES):
        pb = ob.pose.bones[n]
        R = MC @ Matrix(body.R[i].tolist()) @ MC.transposed()
        M = (R @ pb.bone.matrix_local.to_3x3()).to_4x4()
        M.translation = bv(body.P[i])
        pb.matrix = M
        bpy.context.view_layer.update()


def body(**k):
    c = np.zeros(len(CH))
    for n, v in k.items():
        if n in ("la", "ra", "ll", "rl"):
            c[CI[n + "0"]:CI[n + "0"] + len(v)] = v
        else:
            c[CI[n]] = v
    b = Body(c)
    b.ground()
    return b


STAND = dict(la=(6, 24, 14, 16), ra=(6, 24, 14, 16), ll=(2, 8, 10, 4, 2), rl=(2, 8, 10, 4, 2))
ACT = {"moose": dict(sp=14, hp=-10, la=(34, 34, 40, 76), ra=(34, 34, 40, 76), ll=(26, 14, 12, 34, 6), rl=(4, 14, 14, 26, 18)),
       "comet": dict(sp=16, sy=-16, hp=-10, hy=14, la=(74, 20, 16, 52), ra=(30, 34, 24, 88), ll=(52, 14, 10, 66, 12), rl=(-10, 14, 16, 40, 40)),
       "regent": dict(sp=-6, hp=-6, hy=-12, la=(12, 88, 0, 24), ra=(18, 40, 62, 96), ll=(14, 9, 14, 12, 0), rl=(-6, 9, 14, 6, 10))}


def lights(col):
    """two directions and an ambient, without shadows: what the PS1 has"""
    for n, d, e, c in (("key", (.62, 1, -.75), 2.5, (1, .97, .92)), ("side", (-1, .25, -.2), .9, (.75, .86, 1)), ("back", (-.4, -1, -.5), 2.0, (1, .97, .92))):
        l = bpy.data.lights.new(n, "SUN")
        l.energy, l.color, l.use_shadow = e, c, False
        ob = bpy.data.objects.new(n, l)
        ob.rotation_euler = Vector(d).to_track_quat("-Z", "Y").to_euler()
        col.objects.link(ob)


def camera():
    c = bpy.data.objects.new("camera", bpy.data.cameras.new("camera"))
    bpy.context.scene.collection.objects.link(c)
    bpy.context.scene.camera = c
    return c


def shoot(cam, path, yaw, at, dist, w, h, lens=60, up=.12, samples=24, filt=1.5):
    sc = bpy.context.scene
    a = math.radians(yaw)
    cam.location = Vector((math.sin(a) * dist, -math.cos(a) * dist, at[2] + dist * up))
    cam.rotation_euler = (Vector(at) - cam.location).to_track_quat("-Z", "Y").to_euler()
    cam.data.lens = lens
    sc.render.resolution_x, sc.render.resolution_y, sc.render.resolution_percentage = w, h, 100
    sc.cycles.samples, sc.cycles.pixel_filter_type, sc.cycles.filter_width = samples, "BLACKMAN_HARRIS" if filt > .1 else "BOX", filt
    sc.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)


def one(make, quick=False):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    o, m = wrestlers.make(make)
    n = o["name"]
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device, sc.cycles.use_denoising, sc.cycles.max_bounces = "CPU", False, 0
    sc.render.threads_mode, sc.render.threads = "FIXED", 1
    sc.view_settings.view_transform = "Standard"
    sc.render.film_transparent = True
    sc.world = bpy.data.worlds.new("w")
    sc.world.use_nodes = True
    sc.world.node_tree.nodes["Background"].inputs[0].default_value = (.8, .85, 1, 1)
    sc.world.node_tree.nodes["Background"].inputs[1].default_value = .3
    game = bpy.data.collections.new("PS1 model")
    sc.collection.children.link(game)
    lo, ar = low(o, m), rig(o, game)
    game.objects.link(lo)
    lo.parent = ar
    lo.modifiers.new("rig", "ARMATURE").object = ar
    lights(sc.collection)
    cam = camera()
    mid = (0, 0, .97)
    pose(ar, body(**STAND))
    for v, a in (("front", 0), ("side", 90), ("back", 180)):
        shoot(cam, OUT / (n + "_%s.png" % v), a, mid, 3.75, 480, 760, samples=16)
    shoot(cam, OUT / (n + "_face.png"), -24, (0, -.05, 1.62), 1.5, 480, 480, samples=16)
    pose(ar, body(**ACT[n]))
    shoot(cam, OUT / (n + "_action.png"), -30, mid, 3.75, 640, 760, samples=16)
    shoot(cam, OUT / (n + "_console.png"), -30, mid, 3.75, 200, 238, samples=4, filt=.01)   # as large as a close-up on a 320 x 240 screen
    # the polygons themselves: lines over a dark body
    w = lo.copy()
    w.data = lo.data.copy()
    game.objects.link(w)
    for ob, c in ((w, (.1, .85, 1)), (lo, (.012, .016, .03))):
        old = [x for x in ob.data.materials] if ob is lo else None
        e = bpy.data.materials.new("line")
        e.use_nodes = True
        e.node_tree.nodes.clear()
        a, b = e.node_tree.nodes.new("ShaderNodeEmission"), e.node_tree.nodes.new("ShaderNodeOutputMaterial")
        a.inputs[0].default_value = (*c, 1)
        e.node_tree.links.new(a.outputs[0], b.inputs[0])
        for i in range(len(ob.data.materials)):
            ob.data.materials[i] = e
    x = w.modifiers.new("wire", "WIREFRAME")
    x.thickness = .005
    shoot(cam, OUT / (n + "_wire.png"), -30, mid, 3.75, 640, 760, samples=16)
    bpy.data.objects.remove(w)
    for i, x in enumerate(old):
        lo.data.materials[i] = x
    if not quick:
        for ob in (lo, ar):
            ob.select_set(True)
        pose(ar, body(**STAND))
        bpy.ops.export_scene.gltf(filepath=str(OUT / (n + ".glb")), use_selection=True, export_yup=True)
        sc["about"] = "Ringside: %s" % o["title"]
        bpy.ops.wm.save_as_mainfile(filepath=str(OUT / (n + ".blend")), compress=True)
    print("%s: %d vertices, %d polygons, %d colours" % (o["title"], len(m.v), len(m.q), len(set(m.col))))


if __name__ == "__main__":
    quick = "-q" in sys.argv
    for f in wrestlers.CAST:
        if f.__name__ in sys.argv[2:]:
            one(f, quick)
