"""Read-only GLB/metadata compatibility checks. Does not build or launch the C++ game."""
from pathlib import Path
import json
import math
import re
import struct

ROOT = Path(__file__).resolve().parents[1] / "SimpleGame/Resources/Art/LowPoly"
FORMATS = {5120: "b", 5121: "B", 5122: "h", 5123: "H", 5125: "I", 5126: "f"}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def supports_schema(version, major):
    if not isinstance(version, str) or not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
        return False
    parts = [int(part) for part in version.split(".")]
    return parts[0] == major and all(part <= 0xFFFFFFFF for part in parts)


def metadata(relative, major):
    data = json.loads((ROOT / relative).read_text(encoding="utf-8"))
    assert supports_schema(data.get("schema_version"), major), (
        f"Unsupported schema in {relative}: {data.get('schema_version')} (expected {major}.x)")
    return data


class Glb:
    def __init__(self, path):
        self.path = path
        raw = path.read_bytes()
        magic, version, length = struct.unpack_from("<III", raw)
        assert magic == 0x46546C67 and version == 2 and length == len(raw), path
        offset, chunks = 12, {}
        while offset < length:
            size, kind = struct.unpack_from("<II", raw, offset)
            assert size % 4 == 0 and offset + 8 + size <= length
            chunks[kind] = raw[offset+8:offset+8+size]
            offset += 8 + size
        self.data = json.loads(chunks[0x4E4F534A])
        self.binary = chunks.get(0x004E4942, b"")
        if self.data.get("textures"):
            assert self.data.get("images"), f"Textured asset is missing images: {path}"
            assert all("uri" not in img and "bufferView" in img and
                       img.get("mimeType") in {"image/png", "image/jpeg"}
                       for img in self.data["images"]), f"Texture is not embedded: {path}"
        assert all("uri" not in b for b in self.data.get("buffers", []))

    def accessor(self, index):
        a = self.data["accessors"][index]
        assert "sparse" not in a, f"Current art unexpectedly has sparse data: {self.path}"
        view = self.data["bufferViews"][a["bufferView"]]
        components = WIDTHS[a["type"]]
        fmt = "<" + FORMATS[a["componentType"]] * components
        size = struct.calcsize(fmt)
        stride = view.get("byteStride", size)
        base = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        assert a.get("byteOffset", 0) + (a["count"]-1)*stride + size <= view["byteLength"]
        values = [struct.unpack_from(fmt, self.binary, base+i*stride) for i in range(a["count"])]
        if a.get("normalized"):
            maximum = {5120: 127, 5121: 255, 5122: 32767, 5123: 65535}[a["componentType"]]
            values = [tuple(max(-1, v/maximum) for v in row) for row in values]
        assert all(math.isfinite(v) for row in values for v in row)
        return values

    def verify(self):
        d = self.data
        for skin in d.get("skins", []):
            assert 0 < len(skin["joints"]) <= 128
            assert len({d["nodes"][j]["name"] for j in skin["joints"]}) == len(skin["joints"])
            assert len(self.accessor(skin["inverseBindMatrices"])) == len(skin["joints"])
        for node in d["nodes"]:
            if "mesh" not in node:
                continue
            for p in d["meshes"][node["mesh"]]["primitives"]:
                assert p.get("mode", 4) == 4 and "targets" not in p and "NORMAL" in p["attributes"]
                attributes = {key: self.accessor(a) for key, a in p["attributes"].items()}
                count = len(attributes["POSITION"])
                assert len(attributes["NORMAL"]) == count
                indices = self.accessor(p["indices"]) if "indices" in p else [(i,) for i in range(count)]
                assert len(indices) % 3 == 0 and all(0 <= i[0] < count for i in indices)
                if "skin" in node:
                    joint_count = len(d["skins"][node["skin"]]["joints"])
                    assert "JOINTS_0" in attributes and "WEIGHTS_0" in attributes
                    assert "JOINTS_2" not in attributes
                    for i in range(count):
                        total = 0
                        for group in (0, 1):
                            if f"JOINTS_{group}" not in attributes:
                                continue
                            for joint, weight in zip(attributes[f"JOINTS_{group}"][i], attributes[f"WEIGHTS_{group}"][i]):
                                assert 0 <= joint < joint_count and weight >= 0
                                total += weight
                        assert abs(total-1) < .0002, (self.path, total)
        for clip in d.get("animations", []):
            for channel in clip["channels"]:
                assert channel["target"]["path"] in {"translation", "rotation", "scale"}
                sampler = clip["samplers"][channel["sampler"]]
                times = self.accessor(sampler["input"])
                assert times and times[0][0] >= 0 and all(a[0] < b[0] for a, b in zip(times, times[1:]))
                interpolation = sampler.get("interpolation", "LINEAR")
                assert interpolation in {"STEP", "LINEAR", "CUBICSPLINE"}
                output = self.accessor(sampler["output"])
                assert len(output) == len(times)*(3 if interpolation == "CUBICSPLINE" else 1)

    def joint_signature(self):
        skin = self.data["skins"][0]
        matrices = self.accessor(skin["inverseBindMatrices"])
        return {self.data["nodes"][j]["name"]: matrix for j, matrix in zip(skin["joints"], matrices)}


def main():
    assert all(supports_schema(v, 2) for v in ("2.0.0", "2.1.0", "2.1.7", "2.10.0"))
    assert not any(supports_schema(v, 2) for v in (
        "1.0.0", "3.0.0", "2", "2.1", "2.1.0.0", "2.x.0", "2.1.0x", "2.-1.0",
        "2.1.999999999999999999999"))
    catalog = metadata("Data/asset_catalog.json", 1)
    presets = metadata("Rigged/Data/npc_rig_bindings.json", 2)["npc_presets"]
    palettes = metadata("Data/palettes.json", 1)["palettes"]
    rigs = metadata("Rigged/Data/rigged_asset_catalog.json", 2)
    clips = metadata("Rigged/Data/animation_clips.json", 2)["clips"]
    assert catalog["units"] == "meters" and catalog["glb_axes"] == {"up": "+Y", "front": "+Z"}
    assert len(rigs["npc_parts"]) == 26 and len(rigs["mobs"]) == 7
    rig_ids = {row["rig_id"] for row in rigs["npc_parts"]} | {row["rig_name"] for row in rigs["mobs"]}
    for row in rigs["npc_parts"]:
        assert isinstance(row["asset_id"], str) and isinstance(row["rig_id"], str)
    for row in rigs["mobs"]:
        assert isinstance(row["mesh_name"], str) and isinstance(row["rig_name"], str)
    for row in clips:
        assert row["rig_id"] in rig_ids and isinstance(row["clip_id"], str)
        assert isinstance(row["loop"], bool)
        assert math.isfinite(row.get("suggested_speed_mps", 0)) and row.get("suggested_speed_mps", 0) >= 0
        assert math.isfinite(row.get("heading_delta_degrees", 0))
    glbs = {}
    for path in sorted(ROOT.rglob("*.glb")):
        glb = Glb(path)
        glb.verify()
        glbs[path] = glb
    for row in catalog["assets"]:
        assert (ROOT / row["file"]).is_file(), row["asset_id"]
    slots = {key: {row["index"]: row["asset_id"] for row in entries} for key, entries in catalog["slots"].items()}
    canonical = glbs[ROOT / "Rigged/Meshes/NPC/SM_NPC_BODY_000_Male.glb"].joint_signature()
    shared_parts = 0
    for path, glb in glbs.items():
        if path.parent != ROOT / "Rigged/Meshes/NPC" or not path.name.startswith("SM_NPC_"):
            continue
        signature = glb.joint_signature()
        assert signature.keys() == canonical.keys(), path
        assert all(max(abs(a-b) for a, b in zip(signature[name], canonical[name])) < .0001 for name in canonical), path
        assert {clip["name"] for clip in glb.data["animations"]} >= {"Idle", "Walk", "Run", "Jump"}
        shared_parts += 1
    for preset in presets:
        parts = preset["part_indices"]
        assert parts["headgear"] < 0 or parts["hair"] == -1
        for slot, index in parts.items():
            assert index in slots[slot] or (index == -1 and slot in {"hair", "accessory", "headgear"})
        for role, index in preset["palette_indices"].items():
            assert index in {row["index"] for row in palettes[role]}
    binding_data = json.loads((ROOT.parents[1] / "LowPolyBindings.json").read_text(encoding="utf-8"))
    assert binding_data["schema_version"] == 2
    bindings = binding_data["bindings"]
    known_ids = {p.stem for p in glbs}
    preset_ids = {p["npc_id"] for p in presets}
    used = set()
    for key, binding in bindings.items():
        assert binding["assets"] and all(value in known_ids or value in preset_ids for value in binding["assets"]), key
        scale = binding.get("scale", 1)
        assert math.isfinite(scale) and scale > 0, key
        assert not binding.get("fit_footprint", False) or scale <= 1, key
        assert all((value in preset_ids) == key.startswith("NPC.") for value in binding["assets"]), key
        used.update(binding["assets"])
    mobs = {p.stem for p in glbs if p.parent.name == "Mobs"}
    assert len(mobs) == 7 and mobs <= used, "Every completed mob must have a runtime binding"
    assert preset_ids - {"NPC_000_Kael"} <= used, "Every resident preset must have a runtime binding"
    kael_id, = bindings["Character.Captain"]["assets"]
    assert kael_id == "CH_COM_Kael"
    kael = next(row for row in catalog["assets"] if row["asset_id"] == kael_id)
    assert kael["rig_id"] == "SK_NPC_Common"
    assert (ROOT / "Source/CH_COM_Kael.blend").is_file()
    kael_glb = glbs[ROOT / kael["file"]]
    assert len(kael_glb.data["skins"]) == 1
    triangles = sum(kael_glb.data["accessors"][p["indices"]]["count"] // 3
                    for mesh in kael_glb.data["meshes"] for p in mesh["primitives"])
    assert triangles == kael["triangles"] < 6500
    assert {clip["name"] for clip in kael_glb.data["animations"]} >= {"Idle", "Walk", "Run"}
    scenery_source = "\n".join((ROOT.parents[3] / f"SimpleGame/{name}.cpp").read_text(encoding="utf-8")
                               for name in ("PlanetGeneration", "PlanetSimulation", "Chapter",
                                            "RecoveryProject", "GardenProject", "HarborProject"))
    for key in re.findall(r'"((?:Environment|Prop|Village|Facility)\.[^"]+)"', scenery_source):
        assert key in bindings, f"Unbound village scenery: {key}"
    architecture = metadata("Data/village_architecture.json", 1)
    assert len(architecture["assets"]) == 33 and len(architecture["themes"]) == 5
    for theme in architecture["themes"]:
        prefix = f"Village.{theme['theme']}."
        homes = [bindings[prefix + f"Home{i}"]["assets"][0] for i in range(3)]
        assert len(set(homes)) == 3
        assert all(prefix + name in bindings for name in theme["landmarks"])
    for row in architecture["assets"]:
        glb = glbs[ROOT / row["file"]]
        assert len(glb.data["meshes"]) == 1 and len(glb.data["materials"]) == 1
        primitives = glb.data["meshes"][0]["primitives"]
        assert len(primitives) == 1 and "COLOR_0" in primitives[0]["attributes"]
        assert 0 < row["triangles"] < 1500
        assert abs(row["bounds_blender"][0][2]) < .00001
        if "_Facility_" in row["asset_id"]:
            positions = glb.accessor(primitives[0]["attributes"]["POSITION"])
            width, depth = (max(p[axis] for p in positions) - min(p[axis] for p in positions)
                            for axis in (0, 2))
            assert width >= 4.8 and depth >= 4.0, f"Quest facility is undersized: {row['asset_id']}"
    nemea = metadata("Data/nemea_assets.json", 1)
    required_clips = {
        "CH_NEM_Arin": {"Idle", "Walk", "Analyze", "ReceiveRecord"},
        "CH_NEM_Rook": {"Idle", "Walk", "Repair", "ReceiveRecord"},
        "CH_NEM_Pico": {"Idle", "Walk", "LiftClamps", "Deliver", "Standby", "Warning"},
        "EN_NEM_ShardCrawler": {"Idle", "Walk", "SlashWindup", "Slash", "Hit", "Death"},
        "EN_NEM_EchoGunner": {"Idle", "Walk", "Aim", "Fire", "Hit", "Death"},
        "EN_NEM_BreachRam": {"Idle", "Walk", "Brace", "Charge", "Recover", "Hit", "Death"},
        "EN_NEM_SealEmitter": {"Idle", "Walk", "Deploy", "Discharge", "Hit", "Death"},
        "BOSS_NEM_SealGuardian": {"Idle", "Walk", "ChargeWindup", "Charge", "BarrageWindup",
                                 "Barrage", "ShockwaveWindup", "Shockwave", "Hit", "Death"},
        "PROP_NEM_WardenTerminal": {"Locked", "Unlock", "Unlocked"},
    }
    named = {row["asset"]["asset_id"]: row for row in nemea["models"]}
    assert len(named) == 13 and required_clips.keys() <= named.keys()
    for asset_id, row in named.items():
        geometry = row["asset"]
        glb = glbs[ROOT / geometry["file"]]
        assert (ROOT / row["blend"]).is_file(), asset_id
        assert abs(geometry["bounds_blender"][0][2]) < .025, asset_id
        triangles = sum(glb.data["accessors"][p["indices"]]["count"] // 3
                        for mesh in glb.data["meshes"] for p in mesh["primitives"])
        assert abs(triangles - geometry["triangles"]) <= 2, asset_id
        if asset_id.startswith("BOSS"):
            assert 19000 <= triangles <= 21000, asset_id
        else:
            assert 0 < triangles < 9000, asset_id
        texture = glb.data["images"][0]
        view = glb.data["bufferViews"][texture["bufferView"]]
        start = view.get("byteOffset", 0)
        assert glb.binary[start:start+8] == b"\x89PNG\r\n\x1a\n", asset_id
        size = 2048 if asset_id.startswith("BOSS") else 1024
        assert struct.unpack_from(">II", glb.binary, start+16) == (size, size), asset_id
        animations = {a["name"]: a for a in glb.data.get("animations", [])}
        assert animations.keys() == {clip["clip_id"] for clip in row["clips"]}, asset_id
        if asset_id in required_clips:
            assert required_clips[asset_id] <= animations.keys(), asset_id
            assert len(glb.data["skins"]) == 1, asset_id
        for name, animation in animations.items():
            if name in {"Locked", "Unlocked", "Standby", "Warning"}:
                continue
            moves = False
            for channel in animation["channels"]:
                sampler = animation["samplers"][channel["sampler"]]
                samples = glb.accessor(sampler["output"])
                for sample in samples[1:]:
                    difference = math.dist(samples[0], sample)
                    if channel["target"]["path"] == "rotation":
                        difference = min(difference, math.dist(samples[0], tuple(-q for q in sample)))
                    moves |= difference > .002
            assert moves, (asset_id, name)
    for asset_id, expected in (("EN_NEM_ShardCrawler", 6), ("EN_NEM_EchoGunner", 2),
                               ("EN_NEM_SealEmitter", 3)):
        glb = glbs[ROOT / named[asset_id]["asset"]["file"]]
        assert sum(n.get("name", "").startswith("leg.") and n["name"].endswith(".upper")
                   for n in glb.data["nodes"]) == expected, asset_id
    for asset_id in ("CH_NEM_Arin", "CH_NEM_Rook", "BOSS_NEM_SealGuardian"):
        assert {"Idle", "Walk", "Run"} <= {clip["clip_id"] for clip in named[asset_id]["clips"]
                                          if clip["reused"]}, asset_id
    for key in ("Prop.Lamp", "Prop.Relay", "NPC.Story", "Character.Captain"):
        assert not bindings[key].get("fit_footprint", False), f"Narrow collision boxes shrink {key}"
    assert all(row["loop"] == (row["clip_id"] in {"Idle", "Walk", "Run"}) for row in clips)
    print(f"PASS {len(glbs)} GLBs: geometry, normals, indices, weights, inverse binds, animation accessors")
    print(f"PASS {len(presets)} NPC presets, palettes, runtime bindings, {shared_parts} parts sharing one named skeleton")
    print(f"PASS {len(clips)} rig clip metadata entries; read-only asset compatibility check only")
    print(f"PASS {len(bindings)} runtime visual profiles, including Kael's skinned portrait model")
    print("PASS 33 village assets: 15 home types, 15 landmarks, 3 facilities; single-material vertex colors")
    print("PASS 13 Nemea models: triangle budgets, embedded textures, skinned rigs and active clips")
    print(f"PASS schema compatibility: rig catalog {rigs['schema_version']}, required loader metadata fields, invalid/major-version rejection")
    print("NOTE: C++ loader / shaders / GPU rendering were not compiled or run.")


if __name__ == "__main__":
    main()
