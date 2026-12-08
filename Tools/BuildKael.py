"""Build Kael's Blender source and game GLB from the crew portrait and common NPC rig."""
import math
from pathlib import Path
import sys

import bmesh
import bpy
from mathutils import Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.dont_write_bytecode = True
from BuildNemea import ART, FPS, RIGGED, import_glb, material, select, tracks
from NemeaMeshes import Kit


ASSET = "CH_COM_Kael"
PALETTE = {
    "skin": "DDB198", "white": "E9D9C7", "iris": "735448", "lip": "9C6864",
    "hair": "382A2D", "hair_ridge": "51403D", "hair_shadow": "281F24",
    "lash": "402A2B", "pupil": "292026", "glint": "F7E8D6",
    "jacket": "AD7740", "jacket_seam": "885D36", "collar": "BD8C53",
    "lining": "473733", "scarf": "624147", "scarf_fold": "80565A",
    "scarf_shadow": "51353E", "strap": "32303A", "webbing": "524954",
    "metal": "7C8084", "rubber": "2C2D36", "cyan": "78DFEA",
    "trousers": "464345", "leather": "51403C",
}
SHARED_CLIPS = {"Idle", "Walk", "Run", "Jump", "Turn_L_45", "Turn_R_45", "Turn_L_90", "Turn_R_90"}
PARTS = {
    "BODY_001_Female": ("Face and hands", {}),
    "TOP_001_WorkJacket": ("Pilot jacket", {"cloth": "jacket", "trim": "jacket_seam",
                                           "dark": "lining", "metal": "metal"}),
    "BOTTOM_001_CargoPants": ("Flight trousers", {"cloth": "trousers"}),
    "FOOTWEAR_001_WorkBoots": ("Flight boots", {"dark": "rubber", "trim": "leather"}),
}


def fitted_parts(materials):
    rig = None
    meshes = []
    for part_id, (label, overrides) in PARTS.items():
        source, (mesh,) = import_glb(RIGGED / "NPC" / f"SM_NPC_{part_id}.glb")
        if rig is None:
            rig = source
        else:
            for bone in source.data.bones:
                expected = rig.data.bones[bone.name].matrix_local
                assert max(abs(a - b) for row, other in zip(expected, bone.matrix_local)
                           for a, b in zip(row, other)) < .0001
            mesh.parent = rig
            for modifier in mesh.modifiers:
                if modifier.type == "ARMATURE":
                    modifier.object = rig
            bpy.data.objects.remove(source, do_unlink=True)
        mesh.name = label
        for index, original in enumerate(mesh.data.materials):
            role = original.name.split(".")[0].removeprefix("M_NPC_")
            mesh.data.materials[index] = materials[overrides.get(role, role)]
        meshes.append(mesh)
    return rig, meshes


def facial_features(materials, rig, body):
    # Replace the square features from the modular skin with portrait-shaped geometry.
    skin_index = next(i for i, mat in enumerate(body.data.materials) if mat == materials["skin"])
    mesh = bmesh.new()
    mesh.from_mesh(body.data)
    bmesh.ops.delete(mesh, geom=[f for f in mesh.faces if f.material_index != skin_index],
                     context="FACES")
    for vertex in mesh.verts:
        if vertex.co.z > 1.24:
            chin = max(0, 1 - abs(vertex.co.z - 1.30) / .21)
            vertex.co.x *= .92 - .16 * chin
    mesh.to_mesh(body.data)
    mesh.free()
    body.data.update()

    face = Kit(materials)

    def patch(points, surface, depth):
        center = (sum(x for x, _ in points) / len(points), sum(z for _, z in points) / len(points))
        outline = []
        for i, (x, z) in enumerate(points):
            u, v = points[(i + 1) % len(points)]
            outline.extend(((x,z),((x + u) / 2,(z + v) / 2)))
        front = []
        for x, z in [*outline, center]:
            hit, point, _, _ = body.ray_cast((x,-1,z), (0,1,0))
            assert hit
            front.append((x, point.y - depth, z))
        middle = len(outline)
        face.add(front, [(middle,i,(i+1)%middle) for i in range(middle)], surface, "head")

    for side in (-1, 1):
        def mirror(points):
            return [(side*x,z) for x,z in points]
        patch(mirror([(.045,1.507),(.064,1.527),(.117,1.535),(.154,1.523),
                      (.127,1.505),(.079,1.497)]), "lash", .007)
        patch(mirror([(.050,1.507),(.067,1.522),(.116,1.528),(.146,1.522),
                      (.123,1.506),(.078,1.500)]), "white", .010)
        for radius_x, radius_z, surface, depth in ((.024,.018,"iris",.018),(.011,.012,"pupil",.024)):
            patch(mirror([(.093 + radius_x * math.cos(t), 1.515 + radius_z * math.sin(t))
                          for t in (math.tau * i / 10 for i in range(10))]), surface, depth)
        patch(mirror([(.082,1.518),(.087,1.525),(.095,1.524),(.091,1.518)]), "glint", .031)
        patch(mirror([(.049,1.557),(.091,1.572),(.136,1.575),(.156,1.569),
                      (.104,1.565),(.049,1.549)]), "hair", .012)
    patch([(-.039,1.362),(-.012,1.368),(0,1.366),(.015,1.369),(.037,1.361),
           (.013,1.353),(-.014,1.353)], "lip", .009)
    return face.object("Portrait eyes and expression", rig)


def lock(kit, path, surface, sides=7):
    """Shape a tapered lock along an asymmetric profile, keeping its ridges faceted."""
    points = [Vector(row[:3]) for row in path]
    loops = []
    for i, (point, (_, _, _, width, depth)) in enumerate(zip(points, path)):
        tangent = (points[min(i + 1, len(points) - 1)] - points[max(0, i - 1)]).normalized()
        side = tangent.cross(Vector((0, 1, 0))).normalized()
        normal = tangent.cross(side).normalized()
        loops.append([point + side * (width * math.cos(a)) + normal * (depth * math.sin(a))
                      for a in (step * math.tau / sides for step in range(sides))])
    kit.rings(loops, surface, "head")


def hairstyle(materials, rig):
    hair = Kit(materials)
    # Controlled hairline: the front of the lowest crown ring stays above the eyebrows.
    loops = []
    for width, depth, middle, height, dip in ((.257,.253,.008,1.61,.151),
                                                (.268,.275,.013,1.67,.094),
                                                (.244,.250,.020,1.75,.025),
                                                (.187,.189,.028,1.812,.012),
                                                (.095,.120,.037,1.854,.003)):
        ring = []
        for i in range(18):
            angle = i * math.tau / 18
            ring.append((width * math.cos(angle), middle + depth * math.sin(angle),
                         height - dip * max(0, math.sin(angle))))
        loops.append(ring)
    hair.rings(loops, "hair", "head")
    # The ponytail is tied high and falls back to shoulder level before sweeping to one side.
    lock(hair, [( .025,.191,1.693,.107,.104), (.041,.288,1.731,.119,.115),
                ( .089,.365,1.640,.121,.106), (.133,.378,1.478,.109,.088),
                ( .164,.310,1.310,.075,.054), (.207,.242,1.195,.031,.028),
                ( .251,.230,1.164,.004,.004)], "hair_shadow", 10)
    lock(hair, [( .011,.266,1.716,.060,.061), (.063,.363,1.680,.066,.064),
                ( .100,.424,1.535,.058,.048), (.121,.404,1.376,.035,.033),
                ( .185,.337,1.228,.006,.006)], "hair")
    lock(hair, [( .077,.284,1.735,.036,.028), (.151,.385,1.632,.045,.043),
                ( .181,.417,1.506,.036,.037), (.175,.375,1.366,.019,.015),
                ( .202,.304,1.288,.004,.004)], "hair_ridge")
    hair.axis((.009,.234,1.695),(.026,.273,1.717),.112,"scarf_shadow","head",10,end=.104)
    # Broad swept fringe and longer loose strands draw the portrait's asymmetric silhouette.
    lock(hair, [( .125,-.078,1.819,.075,.046), (.073,-.215,1.773,.093,.060),
                (-.010,-.286,1.687,.094,.040), (-.106,-.300,1.607,.062,.029),
                (-.177,-.255,1.572,.006,.006)], "hair")
    lock(hair, [( .111,-.121,1.817,.036,.025), (.007,-.248,1.763,.047,.031),
                (-.125,-.292,1.666,.036,.029), (-.188,-.268,1.558,.025,.021),
                (-.201,-.222,1.494,.004,.004)], "hair_ridge")
    lock(hair, [( .153,-.095,1.797,.057,.043), (.205,-.221,1.718,.049,.043),
                ( .242,-.226,1.603,.040,.032), (.239,-.203,1.465,.024,.016),
                ( .203,-.214,1.373,.004,.004)], "hair")
    lock(hair, [(-.141,-.106,1.762,.058,.046), (-.216,-.187,1.662,.055,.047),
                (-.254,-.164,1.546,.041,.031), (-.256,-.158,1.385,.019,.019),
                (-.228,-.175,1.305,.004,.004)], "hair_shadow")
    lock(hair, [(.250,.014,1.610,.042,.032),(.256,-.060,1.507,.024,.019),
                (.258,-.104,1.402,.004,.004)], "hair_ridge")
    return hair.object("Swept fringe and ponytail", rig)


def ribbon(kit, points, width, surface, joint, thickness=.012):
    """A folded strip with connected rings whose runs follow the jacket surface."""
    points = [Vector(p) for p in points]
    widths = [width] * len(points) if isinstance(width, float) else width
    loops = []
    for i, point in enumerate(points):
        tangent = points[min(i + 1, len(points) - 1)] - points[max(0, i - 1)]
        across = Vector((tangent.z, 0, -tangent.x)).normalized() * (widths[i] / 2)
        back = Vector((0, thickness, 0))
        loops.append([point - across, point + across, point + across + back,
                      point - across + back])
    kit.rings(loops, surface, joint)


def wardrobe(materials, rig):
    jacket = Kit(materials)
    scarf = Kit(materials)
    harness = Kit(materials)
    for sign in (-1, 1):
        jacket.rings([[(sign*x,y,z) for x,y,z in loop] for loop in (
            ((.076,-.182,.967),(.214,-.182,1.010),(.226,-.142,1.029),(.081,-.150,.975)),
            ((.123,-.178,1.097),(.265,-.102,1.166),(.257,-.063,1.156),(.109,-.143,1.092)),
            ((.12,.081,1.153),(.235,.103,1.17),(.212,.124,1.135),(.106,.102,1.126)),
        )], "collar", "chest")
        jacket.box((sign*.192,-.179,.771),(.102,.040,.125),"jacket_seam","spine")
        jacket.box((sign*.192,-.203,.803),(.096,.015,.021),"collar","spine",.004)
        arm = "upper_arm.L" if sign > 0 else "upper_arm.R"
        jacket.box((sign*.338,-.105,.986),(.102,.042,.055),"jacket_seam",arm)
        jacket.box((sign*.336,-.129,.984),(.065,.012,.019),"collar",arm,.003)
    scarf.shell((0,.007,1.125),[
        (-.031,.284,.246,.077),(.001,.321,.292,.088),(.054,.303,.285,.085),
        (.088,.271,.240,.076),(.095,.237,.207,.071),
    ],"scarf","neck")
    for surface, width, points in (
        ("scarf_shadow", [.21,.23,.18,.015],
         [(0,-.140,1.120),(-.012,-.185,1.061),(-.035,-.228,.995),(-.078,-.202,.920)]),
        ("scarf", [.08,.12,.09,.016],
         [(-.109,-.134,1.136),(-.088,-.205,1.077),(-.033,-.241,1.019),(.088,-.165,1.101)]),
        ("scarf_fold", [.06,.071,.053,.012],
         [(.117,-.109,1.160),(.083,-.176,1.133),(-.018,-.210,1.097),(-.102,-.175,1.101)]),
    ):
        # Scarf sections use the torso joint so the drape follows the coat during running.
        ribbon(scarf, points, width, surface, "chest", thickness=.024)
    for sign in (-1, 1):
        ribbon(harness, [(sign*.221,-.081,1.134),(sign*.217,-.175,1.066),
                         (sign*.181,-.217,.976),(sign*.158,-.220,.878)],
               .055, "strap", "chest")
        ribbon(harness, [(sign*.219,.085,1.136),(sign*.186,.159,1.067),
                         (sign*.137,.173,.965)], .055, "strap", "chest")
    ribbon(harness, [(-.223,-.189,.930),(-.137,-.245,.885),(-.028,-.238,.844),
                     (.099,-.217,.809),(.228,-.172,.761)], .065,"strap","spine")
    ribbon(harness, [(.155,-.232,.904),(.164,-.217,.839),(.192,-.200,.747)],
           .050,"webbing","spine")
    harness.box((-.053,-.257,.853),(.069,.024,.059),"metal","spine",.008)
    harness.box((-.054,-.271,.854),(.041,.010,.033),"strap","spine",.004)
    harness.axis((-.191,-.210,.982),(-.191,-.263,.982),.049,"metal","chest",12,end=.045)
    harness.axis((-.191,-.262,.982),(-.191,-.273,.982),.035,"strap","chest",12)
    harness.box((.185,-.249,.961),(.066,.067,.115),"metal","chest",.009)
    harness.box((.185,-.288,.963),(.047,.015,.074),"rubber","chest",.006)
    harness.box((.185,-.297,.968),(.025,.010,.049),"cyan","chest",.004)
    return [jacket.object("Raised flight collar and pockets", rig),
            scarf.object("Layered burgundy scarf", rig),
            harness.object("Flight harness and communicator", rig)]


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.fps = FPS
    mats = {key: material(key.replace("_", " ").title(), color, .4 if key == "cyan" else 0)
            for key, color in PALETTE.items()}
    rig, meshes = fitted_parts(mats)
    rig.name = "Kael Common Rig"
    rig.show_in_front = True
    clips = tracks(rig, SHARED_CLIPS)
    assert clips == SHARED_CLIPS
    meshes.extend([facial_features(mats, rig, meshes[0]), hairstyle(mats, rig),
                   *wardrobe(mats, rig)])
    rig.scale = (.925,) * 3
    bpy.context.view_layer.update()
    triangles = 0
    for mesh in meshes:
        mesh.data.calc_loop_triangles()
        triangles += len(mesh.data.loop_triangles)
    assert 0 < triangles < 6500

    for area in bpy.context.screen.areas:
        if area.type == "VIEW_3D":
            space = area.spaces.active
            space.region_3d.view_rotation = Vector((3, -8, 2.4)).to_track_quat("Z", "Y")
            space.region_3d.view_location = (0, 0, .86)
            space.region_3d.view_distance = 3.05
            space.region_3d.view_perspective = "ORTHO"
            space.shading.color_type = "MATERIAL"
            space.overlay.show_overlays = False
    bpy.context.preferences.filepaths.save_version = 0
    source = ART / "Source" / f"{ASSET}.blend"
    glb = ART / "Meshes" / "COM" / f"{ASSET}.glb"
    glb.parent.mkdir(parents=True, exist_ok=True)
    idle = next(track for track in rig.animation_data.nla_tracks if track.name == "Idle")
    rig.animation_data.action = idle.strips[0].action
    scene.frame_end = round(rig.animation_data.action.frame_range[1])
    scene.frame_set(1)
    select([rig], rig)
    bpy.ops.wm.save_as_mainfile(filepath=str(source), compress=True)

    # Save editable components above, then merge them into one skinned runtime mesh.
    rig.animation_data.action = None
    for track in rig.animation_data.nla_tracks:
        track.mute = False
    select(meshes, meshes[0])
    bpy.ops.object.join()
    mesh = bpy.context.object
    mesh.name = ASSET
    select([mesh, rig], rig)
    bpy.ops.export_scene.gltf(filepath=str(glb), export_format="GLB", use_selection=True,
                              export_animation_mode="NLA_TRACKS", export_frame_range=False,
                              export_cameras=False, export_lights=False)
    print(f"{ASSET}: {triangles} triangles, shared clips {sorted(clips)}", flush=True)


if __name__ == "__main__":
    build()
