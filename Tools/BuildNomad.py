"""Build the Nomad explorer and render its preview with Blender in background mode."""
import json
import math
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector


ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / "SimpleGame/Resources/Art/LowPoly"
ASSET = "SM_COM_SHIP_001_Nomad"
MODEL = ART / "Meshes/COM" / f"{ASSET}.glb"
SOURCE = ART / "Source/NomadExplorer.blend"
PREVIEW = ART / "Previews/NomadExplorer.png"


def material(name, rgb, metallic, roughness, emission=0):
    def linear(v):
        return v / 12.92 if v < .04045 else ((v + .055) / 1.055) ** 2.4

    color = tuple(linear(int(rgb[i:i+2], 16) / 255) for i in (0, 2, 4)) + (1,)
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = color
    mat.use_nodes = True
    shader = next(node for node in mat.node_tree.nodes if node.type == "BSDF_PRINCIPLED")
    shader.inputs["Base Color"].default_value = color
    shader.inputs["Metallic"].default_value = metallic
    shader.inputs["Roughness"].default_value = roughness
    if emission:
        shader.inputs["Emission Color"].default_value = color
        shader.inputs["Emission Strength"].default_value = emission
    return mat


def finish(obj, name, mat, bevel=0, smooth=False):
    obj.name = name
    obj.data.materials.append(mat)
    if smooth:
        for face in obj.data.polygons:
            face.use_smooth = True
    if bevel:
        rounded = obj.modifiers.new("Machined edge radius", "BEVEL")
        rounded.width = bevel
        rounded.segments = 3
        rounded.harden_normals = True
        obj.modifiers.new("Weighted panel normals", "WEIGHTED_NORMAL")
    return obj


def mesh(name, vertices, faces, mat, bevel=0, smooth=False):
    data = bpy.data.meshes.new(name)
    data.from_pydata(vertices, [], faces)
    data.update()
    bm = bmesh.new()
    bm.from_mesh(data)
    bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
    bm.to_mesh(data)
    bm.free()
    obj = bpy.data.objects.new(name, data)
    bpy.context.collection.objects.link(obj)
    return finish(obj, name, mat, bevel, smooth)


def loft(name, stations, mat, x_center=0, sides=40, exponent=.82, lower_trim=None):
    """Sections lie in X/Z planes. Each station is Y, half width, belly Z and crown Z."""
    points = []
    for y, width, low, high in stations:
        for i in range(sides):
            angle = math.tau * i / sides
            c, s = math.cos(angle), math.sin(angle)
            center = (high + low) / 2
            points.append((x_center + width * math.copysign(abs(c)**exponent, c), y,
                           center + (high-low)/2 * math.copysign(abs(s)**exponent, s)))
    count = len(stations)
    faces = [tuple(range(sides)), tuple(range((count-1)*sides, count*sides))]
    for section in range(count-1):
        for i in range(sides):
            a = section*sides + i
            b = section*sides + (i+1) % sides
            faces.append((a, b, b+sides, a+sides))
    obj = mesh(name, points, faces, mat, smooth=True)
    if lower_trim:
        obj.data.materials.append(lower_trim)
        for face in obj.data.polygons:
            angles = [math.sin(math.tau * (index % sides) / sides) for index in face.vertices]
            if sum(angles) < 0:
                face.material_index = 1
    return obj


def plate(name, top, bottom_delta, mat, bevel=.015):
    count = len(top)
    bottom = [tuple(Vector(p) + Vector(bottom_delta)) for p in top]
    faces = [tuple(range(count)), tuple(range(count, count*2))]
    faces.extend((i, (i+1) % count, (i+1) % count+count, i+count) for i in range(count))
    return mesh(name, list(top)+bottom, faces, mat, bevel)


def block(name, at, dimensions, mat, bevel=.013):
    bpy.ops.mesh.primitive_cube_add(size=1, location=at)
    obj = bpy.context.object
    obj.dimensions = dimensions
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return finish(obj, name, mat, bevel)


def tube(name, a, b, radius, mat, sides=20):
    a, b = Vector(a), Vector(b)
    bpy.ops.mesh.primitive_cylinder_add(vertices=sides, radius=radius,
                                       depth=(b-a).length, location=(a+b)*.5)
    obj = bpy.context.object
    obj.rotation_euler = (b-a).to_track_quat("Z", "Y").to_euler()
    finish(obj, name, mat)
    for face in obj.data.polygons:
        face.use_smooth = len(face.vertices) == 4
    return obj


def nozzle(name, x, y, z, profile, mat):
    """Turn a radial profile into a hollow part with a continuous rounded rim."""
    sides = 48
    points = [(x + r*math.cos(i*math.tau/sides), y + axial,
               z + r*math.sin(i*math.tau/sides))
              for axial, r in profile for i in range(sides)]
    faces = []
    for ring in range(len(profile)):
        next_ring = (ring + 1) % len(profile)
        for i in range(sides):
            j = (i+1) % sides
            faces.append((ring*sides+i, ring*sides+j, next_ring*sides+j, next_ring*sides+i))
    return mesh(name, points, faces, mat, smooth=True)


def build():
    ivory = material("Ivory ceramic hull", "D9E4E7", .34, .29)
    slate = material("Blue-gray structural alloy", "465969", .57, .37)
    rubber = material("Carbon insulation", "1A2735", .23, .49)
    gold = material("Rescue amber", "F6A545", .40, .30)
    metal = material("Satin couplings", "869BAA", .63, .34)
    glass = material("Polarized cobalt canopy", "235578", .50, .17)
    cyan = material("Cyan position and propulsion lamps", "43D8EE", .30, .32, .65)
    red = material("Port running lamp", "EA6549", .25, .32, .46)

    loft("Central pressure hull", [
        (-1.60, .07, .55, .64), (-1.52, .21, .48, .75), (-1.34, .36, .44, .87),
        (-1.10, .47, .40, 1.00), (-.83, .57, .37, 1.10), (-.53, .66, .35, 1.14),
        (-.17, .72, .33, 1.15), (.22, .74, .32, 1.15), (.53, .74, .32, 1.12),
        (.83, .70, .34, 1.05), (1.12, .63, .36, .96), (1.30, .55, .43, .86),
    ], ivory, sides=64)
    loft("Armored keel", [
        (-1.29, .19, .46, .54), (-.89, .41, .33, .69), (-.30, .57, .25, .75),
        (.34, .58, .25, .74), (.90, .55, .28, .73), (1.26, .45, .37, .78),
    ], slate, sides=48)
    loft("Continuous cockpit glazing and frame", [
        (-1.24, .12, .91, 1.006), (-1.15, .21, .92, 1.077), (-1.01, .31, .92, 1.190),
        (-.84, .405, .93, 1.326), (-.67, .461, .95, 1.421), (-.43, .485, .96, 1.473),
        (-.19, .483, .97, 1.481), (.02, .477, .965, 1.462), (.25, .43, .956, 1.411),
        (.42, .371, .949, 1.343), (.55, .303, .941, 1.264), (.65, .182, .936, 1.155),
    ], glass, sides=64, lower_trim=rubber)
    for x in (-.105, .105):
        plate("Nose rescue stripe", [(x-.04, -1.47, .795), (x+.04, -1.47, .795),
                                     (x+.06, -1.19, .974), (x-.06, -1.19, .974)],
              (0, 0, -.027), gold, .006)
    block("Dorsal survey pallet", (0, .83, 1.05), (.82, .56, .16), slate, .034)
    for x in (-.29, 0, .29):
        block("Ribbed survey equipment cover", (x, .84, 1.14), (.24, .46, .045), metal)

    for side in (-1, 1):
        def wing(points):
            return [(side*x, y, z) for x, y, z in points]

        plate("Swept wing armor", wing([
            (.52, -.47, .68), (.92, -.26, .64), (1.43, .08, .59),
            (1.80, .41, .56), (1.80, .63, .54), (1.41, .96, .58),
            (.55, .84, .70),
        ]), (0, 0, -.135), ivory, .034)
        plate("Wing amber flash", wing([
            (1.51, .21, .605), (1.765, .43, .576), (1.765, .62, .562),
            (1.57, .79, .577), (1.57, .58, .588),
        ]), (0, 0, -.035), gold, .011)
        plate("Trailing aileron", wing([
            (.77, .78, .626), (1.38, .83, .59), (1.44, .95, .59), (.82, .99, .612),
        ]), (0, 0, -.08), slate)
        plate("Vertical stabilizer", wing([
            (1.37, .38, .85), (1.46, .74, 1.67), (1.46, 1.10, 1.67), (1.33, 1.30, .88),
        ]), (-side*.09, 0, 0), slate, .026)
        plate("Amber stabilizer crown", wing([
            (1.467, .66, 1.49), (1.467, .74, 1.678),
            (1.467, 1.105, 1.678), (1.467, 1.153, 1.49),
        ]), (-side*.102, 0, 0), gold, .012)
        x = side * 1.23
        loft("VTOL engine nacelle", [
            (-.52, .085, .60, .72), (-.41, .19, .49, .84), (-.21, .27, .44, .95),
            (.04, .31, .40, 1.03), (.30, .32, .40, 1.04), (.60, .32, .38, 1.04),
            (.87, .32, .40, 1.02), (1.16, .30, .42, 1.00), (1.37, .27, .45, .95),
        ], ivory, x_center=x, sides=48)
        nozzle("Titanium exhaust shell", x, 1.30, .71,
               [(0, .268), (.035, .293), (.188, .297), (.257, .277), (.29, .25),
                (.288, .206), (.214, .185), (.109, .207)], slate)
        nozzle("Glowing exhaust ring", x, 1.30, .71,
               [(.25, .207), (.279, .214), (.30, .201), (.30, .174), (.262, .17)], cyan)
        tube("Set-back exhaust throat", (x, 1.46, .71), (x, 1.56, .71), .171, rubber, 48)
        for i in range(6):
            y = .41 + .104*i
            block("Nacelle radiator slot", (side*1.531, y, .82), (.028, .055, .123), rubber, .006)
        block("Nacelle position lamp", (side*1.539, .29, .76), (.042, .095, .046),
              cyan if side == 1 else red, .010)
        tube("Rear landing strut", (side*.98, .69, .45), (side*1.12, .84, .10), .078, metal)
        tube("Landing strut brace", (side*.68, .42, .34), (side*1.12, .84, .10), .036, slate)
        block("Wide landing skid", (side*1.14, .83, .051), (.31, .49, .102), rubber, .025)

    tube("Nose shock absorber", (0, -.94, .41), (0, -1.02, .095), .068, metal)
    block("Nose skid", (0, -1.03, .05), (.29, .39, .10), rubber, .019)
    block("Starboard hatch surround", (.714, -.11, .793), (.115, .41, .36), rubber, .045)
    block("Sealed starboard passenger hatch", (.771, -.11, .787), (.056, .34, .295), slate, .023)
    block("Hatch overhead access lamp", (.797, -.11, .959), (.042, .235, .034), cyan, .010)
    for step in range(3):
        block("Retractable boarding tread", (.80+.083*step, -.225, .53-.108*step),
              (.22, .236, .052), metal, .012)
    return list(bpy.context.scene.objects)


def export(parts):
    # Bake the curves and bevels into one static mesh for the game. Keep the original parts editable.
    bpy.ops.object.select_all(action="DESELECT")
    depsgraph = bpy.context.evaluated_depsgraph_get()
    copies = []
    for part in parts:
        data = bpy.data.meshes.new_from_object(part.evaluated_get(depsgraph))
        obj = bpy.data.objects.new(part.name, data)
        bpy.context.collection.objects.link(obj)
        obj.matrix_world = part.matrix_world.copy()
        obj.select_set(True)
        copies.append(obj)
    bpy.context.view_layer.objects.active = copies[0]
    bpy.ops.object.join()
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    obj = bpy.context.object
    obj.name = obj.data.name = ASSET
    geometry = obj.data
    geometry.calc_loop_triangles()
    bounds = [[f(v.co[i] for v in geometry.vertices) for i in range(3)] for f in (min, max)]
    triangles = len(geometry.loop_triangles)
    assert 8000 <= triangles <= 24000, triangles
    assert bounds[0][0] >= -1.80001 and bounds[1][0] <= 1.80001, bounds
    assert bounds[0][1] >= -1.60001 and bounds[1][1] <= 1.60001, bounds
    assert -1.80001 <= bounds[0][0] <= -1.79 and 1.79 <= bounds[1][0] <= 1.80001, bounds
    assert abs(bounds[0][2]) < .00001, bounds
    bpy.ops.export_scene.gltf(filepath=str(MODEL), export_format="GLB", use_selection=True,
                              export_animations=False, export_cameras=False, export_lights=False)
    record = {"asset_id": ASSET, "mesh_name": ASSET, "category": "ENV_COM",
              "label_ko": "하이폴리 탐사선 노마드", "file": MODEL.relative_to(ART).as_posix(),
              "vertices": len(geometry.vertices), "triangles": triangles, "bounds_blender": bounds,
              "materials": [m.name for m in geometry.materials]}
    bpy.data.objects.remove(obj, do_unlink=True)
    bpy.data.meshes.remove(geometry)
    return record


def studio(parts):
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 40
    scene.cycles.use_denoising = True
    scene.world.color = (.29, .29, .29)
    scene.render.resolution_x = 1280
    scene.render.resolution_y = 820
    scene.render.resolution_percentage = 100
    scene.view_settings.view_transform = "AgX"
    bpy.ops.mesh.primitive_plane_add(size=200, location=(0, 0, -.025))
    ground = bpy.context.object
    ground.name = "Studio floor"
    ground.data.materials.append(material("Studio floor", "33434B", .17, .67))
    target = Vector((0, 0, .63))
    for at, color, power, size in [
        ((2, -4, 5), (.86, .94, 1), 530, 4.2),
        ((-3, -1, 2), (.59, .78, 1), 190, 3.5),
        ((1, 4, 4), (1, .70, .48), 460, 3.4),
    ]:
        bpy.ops.object.light_add(type="AREA", location=at)
        lamp = bpy.context.object
        lamp.data.color = color
        lamp.data.energy = power
        lamp.data.shape = "DISK"
        lamp.data.size = size
        lamp.rotation_euler = (target-lamp.location).to_track_quat("-Z", "Y").to_euler()
    bpy.ops.object.camera_add(location=(5.3, -7.6, 5.0))
    camera = bpy.context.object
    camera.rotation_euler = (target-camera.location).to_track_quat("-Z", "Y").to_euler()
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 5.55
    scene.camera = camera
    scene.render.filepath = "//../Previews/NomadExplorer.png"
    for obj in list(scene.objects):
        if obj not in parts:
            obj.hide_set(True)
    for area in bpy.context.screen.areas:
        if area.type == "VIEW_3D":
            space = area.spaces.active
            space.region_3d.view_rotation = camera.rotation_euler.to_quaternion()
            space.region_3d.view_distance = 6.6
            space.region_3d.view_location = target
            space.region_3d.view_perspective = "ORTHO"
            space.shading.color_type = "MATERIAL"


def main():
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    parts = build()
    record = export(parts)
    catalog_path = ART / "Data/asset_catalog.json"
    catalog = json.loads(catalog_path.read_text(encoding="utf-8"))
    catalog["assets"] = [r for r in catalog["assets"] if r["asset_id"] != ASSET] + [record]
    catalog_path.write_text(json.dumps(catalog, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    studio(parts)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE))
    bpy.context.scene.render.filepath = str(PREVIEW)
    bpy.ops.render.render(write_still=True)
    print("NOMAD COMPLETE", record, flush=True)


if __name__ == "__main__":
    main()
