# Bausteine fuer Low-Poly-Modelle in Blender (Devlog 060): Quader, Pyramidenstuempfe und Prismen zu einem Objekt
# mit Drehpunkt, Materialien in sRGB-Hex, Keyframes in eine gemeinsame Action. Wird von den Erzeuger-Aufrufen ueber
# das Blender-MCP geladen (exec), laeuft aber genauso in Blenders Textfenster.
#
# Masse in Metern, z oben, +x = Blick- bzw. Fahrtrichtung, +y = links. Das Spiel rechnet 1 Tile = 5 m ("scale": 0.2
# in models.json); der glTF-Export dreht nach y-oben, +x bleibt vorn.
import math

import bmesh
import bpy
from mathutils import Vector


def srgb_to_linear(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def material(name, hexcolor):
    """Material mit dieser Grundfarbe (#rrggbb, sRGB). Der Name ist, was models.json unter "colors" anspricht."""
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    h = hexcolor.lstrip("#")
    rgb = [srgb_to_linear(int(h[i:i + 2], 16) / 255.0) for i in (0, 2, 4)]
    if m.node_tree is None:
        m.use_nodes = True
    for n in m.node_tree.nodes:
        if n.type == "BSDF_PRINCIPLED":
            n.inputs["Base Color"].default_value = (*rgb, 1.0)
            n.inputs["Roughness"].default_value = 0.9
    m.diffuse_color = (*rgb, 1.0)
    return m


class Part:
    """Ein Objekt aus einfachen Koerpern. Koordinaten in Modellkoordinaten; finish() legt den Ursprung auf den Drehpunkt."""

    _AXES = {"X": (1, 2, 0), "Y": (2, 0, 1), "Z": (0, 1, 2)}  # (quer 1, quer 2, laengs)

    def __init__(self):
        self.bm = bmesh.new()
        self.mats = []

    def _mi(self, name):
        if name not in self.mats:
            self.mats.append(name)
        return self.mats.index(name)

    def _shell(self, r0, r1, mat):
        n = len(r0)
        faces = [self.bm.faces.new(r0[::-1]), self.bm.faces.new(r1)]
        for i in range(n):
            j = (i + 1) % n
            faces.append(self.bm.faces.new((r0[i], r0[j], r1[j], r1[i])))
        for f in faces:
            f.material_index = self._mi(mat)

    def frustum(self, c0, h0, c1, h1, mat, axis="Z"):
        """Rechteck um c0 mit den Halbmassen h0 (quer zur Achse) zu einem Rechteck um c1 mit h1."""
        a, b, _ = self._AXES[axis]

        def ring(c, h):
            out = []
            for sa, sb in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                p = list(c)
                p[a] += sa * h[0]
                p[b] += sb * h[1]
                out.append(self.bm.verts.new(p))
            return out

        self._shell(ring(c0, h0), ring(c1, h1), mat)

    def box(self, lo, hi, mat):
        cx, cy = (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2
        h = ((hi[0] - lo[0]) / 2, (hi[1] - lo[1]) / 2)
        self.frustum((cx, cy, lo[2]), h, (cx, cy, hi[2]), h, mat)

    def prism(self, c, axis, r, half, n, mat, r1=None, phase=0.0):
        """n-Eck-Prisma um c entlang der Achse, halbe Laenge `half`; r1 = Radius am anderen Ende (Kegelstumpf)."""
        a, b, l = self._AXES[axis]
        rings = []
        for s, rr in ((-1, r), (1, r if r1 is None else r1)):
            ring = []
            for k in range(n):
                ang = phase + 2 * math.pi * k / n
                p = list(c)
                p[a] += rr * math.cos(ang)
                p[b] += rr * math.sin(ang)
                p[l] += s * half
                ring.append(self.bm.verts.new(p))
            rings.append(ring)
        self._shell(rings[0], rings[1], mat)

    def loft(self, rings, mats, cap0=None, cap1=None):
        """Flaeche durch eine Folge von Querschnitten (Rumpf): jeder Ring hat gleich viele Punkte, Segment k (Punkt k
        zu k+1) bekommt das Material mats[k]. cap0/cap1 schliessen Anfang und Ende (Material oder None = offen)."""
        vs = [[self.bm.verts.new(p) for p in ring] for ring in rings]
        n = len(rings[0])
        for a, b in zip(vs, vs[1:]):
            for k in range(n):
                j = (k + 1) % n
                f = self.bm.faces.new((a[k], a[j], b[j], b[k]))
                f.material_index = self._mi(mats[k])
        if cap0:
            self.bm.faces.new(vs[0][::-1]).material_index = self._mi(cap0)
        if cap1:
            self.bm.faces.new(vs[-1]).material_index = self._mi(cap1)

    def sheet(self, corners, nu, nv, bulge, mat):
        """Gewoelbtes Tuch (Segel): Raster zwischen den Ecken [unten-links, unten-rechts, oben-rechts, oben-links],
        in der Mitte um `bulge` (Vektor) ausgebeult; am oberen Rand (der Rah) liegt es glatt an."""
        c = [Vector(p) for p in corners]
        grid = []
        for iv in range(nv + 1):
            v = iv / nv
            row = []
            for iu in range(nu + 1):
                u = iu / nu
                p = c[0].lerp(c[1], u).lerp(c[3].lerp(c[2], u), v)
                w = (1 - (2 * u - 1) ** 2) * math.sin(math.pi * 0.85 * (1 - v))  # oben 0, am Fuss noch knapp halb
                row.append(self.bm.verts.new(p + Vector(bulge) * w))
            grid.append(row)
        for iv in range(nv):
            for iu in range(nu):
                f = self.bm.faces.new((grid[iv][iu], grid[iv][iu + 1], grid[iv + 1][iu + 1], grid[iv + 1][iu]))
                f.material_index = self._mi(mat)

    def gable(self, x0, y0, x1, y1, z0, z1, mat, along="X", end=None):
        """Satteldach (Dreiecksprisma) ueber dem Rechteck, First entlang `along`; `end` = Material der Giebel."""
        if along == "X":
            ym = (y0 + y1) / 2
            rings = [[(x, y0, z0), (x, y1, z0), (x, ym, z1)] for x in (x0, x1)]
        else:
            xm = (x0 + x1) / 2
            rings = [[(x1, y, z0), (x0, y, z0), (xm, y, z1)] for y in (y0, y1)]
        self.loft(rings, [mat, mat, mat], cap0=end or mat, cap1=end or mat)

    def beam(self, a, b, r, mat):
        """Balken/Tau von a nach b mit quadratischem Querschnitt (halbe Kante r)."""
        d = [abs(b[i] - a[i]) for i in range(3)]
        axis = "XYZ"[d.index(max(d))]
        self.frustum(a, (r, r), b, (r, r), mat, axis=axis)

    def finish(self, name, pivot, collection, parent=None):
        bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces[:])
        for v in self.bm.verts:
            v.co -= Vector(pivot)
        me = bpy.data.meshes.new(name)
        self.bm.to_mesh(me)
        self.bm.free()
        for m in self.mats:
            me.materials.append(bpy.data.materials[m])
        ob = bpy.data.objects.new(name, me)
        collection.objects.link(ob)
        place(ob, pivot, parent)
        return ob


def place(ob, pivot, parent=None):
    """Objekt an den Drehpunkt (Modellkoordinaten) setzen; mit Elternteil relativ zu dessen Drehpunkt."""
    ob["pivot"] = list(pivot)
    if parent is not None:
        ob.parent = parent
        ob.location = Vector(pivot) - Vector(parent["pivot"])
    else:
        ob.location = pivot
    ob.rotation_mode = "XYZ"


def empty(name, pivot, collection, parent=None):
    ob = bpy.data.objects.new(name, None)
    ob.empty_display_size = 0.3
    collection.objects.link(ob)
    place(ob, pivot, parent)
    return ob


def fresh_collection(name):
    """Sammlung leeren oder anlegen — ein zweiter Lauf ersetzt das Modell, statt es zu verdoppeln."""
    col = bpy.data.collections.get(name)
    if col is None:
        col = bpy.data.collections.new(name)
        bpy.context.scene.collection.children.link(col)
    for ob in list(col.objects):
        bpy.data.objects.remove(ob, do_unlink=True)
    return col


def animate(action_name, frames, tracks):
    """Keyframes auf jedem Bild 0..frames in *eine* Action (je Objekt ein Slot — der glTF-Export macht daraus eine
    Animation dieses Namens). tracks: [(objekt, "rotation_euler"|"location", index, f(phase 0..1) -> Wert relativ
    zur Ruhelage)]. Bild `frames` wiederholt Bild 0: der Umlauf schliesst sich."""
    act = bpy.data.actions.get(action_name)
    if act is not None:
        bpy.data.actions.remove(act)
    act = bpy.data.actions.new(action_name)
    rest = {}
    for ob, path, index, _ in tracks:
        # Die Ruhelage merkt sich das Objekt selbst: nach einem frueheren Lauf steht es in der Pose von Bild 0, und
        # die ist nicht die Ruhelage, sobald eine Kurve bei Phase 0 nicht null ist.
        key = "ruhe_" + path
        if key not in ob:
            ob[key] = list(getattr(ob, path))
        rest.setdefault((ob.name, path), tuple(ob[key]))
        ad = ob.animation_data_create()
        ad.action = act
    for f in range(frames + 1):
        for ob, path, index, fn in tracks:
            vec = getattr(ob, path)
            vec[index] = rest[(ob.name, path)][index] + fn(f / frames)
            ob.keyframe_insert(path, index=index, frame=f)
    for ob, path, index, _ in tracks:  # zurueck in die Ruhelage; die Kurven bleiben
        getattr(ob, path)[index] = rest[(ob.name, path)][index]
    for layer in act.layers:
        for strip in layer.strips:
            for slot in act.slots:
                bag = strip.channelbag(slot)
                if bag is None:
                    continue
                for fc in bag.fcurves:
                    for kp in fc.keyframe_points:
                        kp.interpolation = "LINEAR"
    scene = bpy.context.scene
    scene.frame_start, scene.frame_end = 0, frames
    scene.render.fps = 24
    scene.frame_set(0)
    return act


def preview_rig(target, distance, collection_name="vorschau"):
    """Kamera, Sonne und heller Himmel fuer Probebilder; liegt in einer eigenen Sammlung und wird nicht exportiert."""
    col = fresh_collection(collection_name)
    scene = bpy.context.scene
    cam = bpy.data.objects.new("kamera", bpy.data.cameras.new("kamera"))
    col.objects.link(cam)
    cam.data.lens = 60
    scene.camera = cam
    sun = bpy.data.objects.new("sonne", bpy.data.lights.new("sonne", "SUN"))
    col.objects.link(sun)
    sun.data.energy = 3.0
    sun.rotation_euler = (math.radians(50), 0, math.radians(120))
    ground = bpy.data.meshes.new("boden")
    bm = bmesh.new()
    s = distance
    bm.faces.new([bm.verts.new(p) for p in ((-s, -s, 0), (s, -s, 0), (s, s, 0), (-s, s, 0))])
    bm.to_mesh(ground)
    bm.free()
    ground.materials.append(material("vorschau_boden", "#8a9a6a"))
    col.objects.link(bpy.data.objects.new("boden", ground))
    world = scene.world or bpy.data.worlds.new("welt")
    scene.world = world
    if world.node_tree is None:
        world.use_nodes = True
    for n in world.node_tree.nodes:
        if n.type == "BACKGROUND":
            n.inputs["Color"].default_value = (0.55, 0.62, 0.72, 1.0)
            n.inputs["Strength"].default_value = 0.9
    look_from(cam, target, distance, yaw_deg=-55, pitch_deg=30)
    return cam


def look_from(cam, target, distance, yaw_deg, pitch_deg):
    yaw, pitch = math.radians(yaw_deg), math.radians(pitch_deg)
    t = Vector(target)
    cam.location = t + Vector((math.cos(yaw) * math.cos(pitch), math.sin(yaw) * math.cos(pitch), math.sin(pitch))) * distance
    cam.rotation_euler = (t - cam.location).to_track_quat("-Z", "Y").to_euler()


def render(path, frame=0, size=900):
    scene = bpy.context.scene
    scene.frame_set(frame)
    scene.render.resolution_x = scene.render.resolution_y = size
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
