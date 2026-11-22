# Exportiert die Sammlung "modell" der geoeffneten .blend als .glb fuer das Spiel (Devlog 060).
#
#   blender -b art/models/cart.blend --python tools/blender/export_glb.py -- assets/models/cart.glb
#
# oder im Blender-MCP: exec(open(...).read()) und export_model(ziel) aufrufen. Die Einstellungen sind genau die, die
# der Leser im Spiel erwartet (data/mesh_asset.h): y oben, nur Position + Material je Flaeche, keine Skins, die
# Animation je Bild abgetastet (linear), alle Objekte einer Action in *einer* glTF-Animation.
import sys

import bpy


def export_model(path, collection="modell"):
    col = bpy.data.collections.get(collection)
    if col is None:
        raise RuntimeError("Sammlung '%s' fehlt" % collection)
    for ob in bpy.context.scene.objects:
        ob.select_set(False)
    for ob in col.all_objects:
        ob.select_set(True)
    bpy.context.scene.frame_set(bpy.context.scene.frame_start)  # die Ruhelage der Knoten ist Bild 0
    bpy.ops.export_scene.gltf(
        filepath=path,
        export_format="GLB",
        use_selection=True,
        export_yup=True,
        export_apply=True,
        export_texcoords=False,
        export_normals=False,
        export_tangents=False,
        export_materials="EXPORT",
        export_cameras=False,
        export_lights=False,
        export_skins=False,
        export_morph=False,
        export_animations=True,
        export_animation_mode="ACTIONS",
        export_force_sampling=True,
        export_frame_step=1,
        export_optimize_animation_size=False,
    )
    return path


if __name__ == "__main__":
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    if len(args) != 1:
        raise SystemExit("Aufruf: blender -b <datei.blend> --python export_glb.py -- <ziel.glb>")
    print("exportiert:", export_model(args[0]))
