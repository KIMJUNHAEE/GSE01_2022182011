"""Rebuild first-planet architecture with Blender 4.2+ in background mode.

blender --background --factory-startup --python Tools/BuildVillageArchitecture.py
Original geometry, opaque vertex colors, one mesh/material per asset. No downloads.
The saved blend is an editable catalogue; only the selected mesh is exported per GLB.
"""
import json
import math
import re
from pathlib import Path

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / "SimpleGame/Resources/Art/LowPoly"
DEST = ART / "Meshes/ELY/Villages"
SOURCE = ART / "Source"
DEST.mkdir(parents=True, exist_ok=True)
SOURCE.mkdir(parents=True, exist_ok=True)
RULES = (ROOT / "SimpleGame/Planet.h").read_text(encoding="utf-8")
FACILITY_WIDTH = float(re.search(r"FacilityWidth = ([\d.]+)", RULES)[1])
FACILITY_DEPTH = float(re.search(r"FacilityDepth = ([\d.]+)", RULES)[1])

PALETTES = [
    ("Nomad", "노마드 착륙장", "D8DDE0", "D98849", "374A59", "99DDE5"),
    ("Residential", "제7 주거구역", "DDD3BC", "458F9A", "405863", "B8EDE2"),
    ("Garden", "정원 마을", "E2DDC7", "729D65", "47615A", "ABDCC4"),
    ("Harbor", "흑항 교역 마을", "8997A3", "E1A33F", "303E50", "8CD4DF"),
    ("Spire", "첨탑 정착지", "A6B1BD", "BA695E", "333D53", "B6C9F5"),
]


def rgba(hex_value):
    # Blender stores linear light; these are the intended display-space colors.
    values = [int(hex_value[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return tuple(v / 12.92 if v < .04045 else ((v + .055) / 1.055) ** 2.4
                 for v in values) + (1,)


class Mesh:
    def __init__(self, palette):
        self.vertices, self.faces, self.colors = [], [], []
        self.palette = [rgba(c) for c in palette] + [rgba("202E39"), rgba("C3B78C")]

    def poly(self, points, faces, color):
        offset = len(self.vertices)
        self.vertices.extend(points)
        self.faces.extend(tuple(offset + i for i in face) for face in faces)
        self.colors.extend([self.palette[color]] * len(faces))

    def box(self, p, size, color=0, angle=0):
        x, y, z = p
        w, d, h = (v / 2 for v in size)
        ca, sa = math.cos(angle), math.sin(angle)
        points = [(x + a * ca - b * sa, y + a * sa + b * ca, z + c)
                  for a, b, c in [(-w, -d, -h), (w, -d, -h), (w, d, -h),
                                  (-w, d, -h), (-w, -d, h), (w, -d, h),
                                  (w, d, h), (-w, d, h)]]
        self.poly(points, [(3, 2, 1, 0), (0, 1, 5, 4), (1, 2, 6, 5),
                           (2, 3, 7, 6), (3, 0, 4, 7), (4, 5, 6, 7)], color)

    def cylinder(self, p, radius, height, color=0, top=None, sides=12, axis=None):
        top = radius if top is None else top
        rotation = Vector((0, 0, 1)).rotation_difference(Vector(axis).normalized()) if axis else None
        points = []
        for z, r in [(-height / 2, radius), (height / 2, top)]:
            for i in range(sides):
                a = i * math.tau / sides
                v = Vector((r * math.cos(a), r * math.sin(a), z))
                if rotation:
                    v = rotation @ v
                points.append(tuple(Vector(p) + v))
        faces = [tuple(reversed(range(sides))), tuple(range(sides, sides * 2))]
        faces.extend((i, (i + 1) % sides, (i + 1) % sides + sides, i + sides)
                     for i in range(sides))
        self.poly(points, faces, color)

    def beam(self, a, b, radius=.06, color=2, sides=6):
        a, b = Vector(a), Vector(b)
        self.cylinder((a + b) / 2, radius, (b - a).length, color, sides=sides, axis=b - a)

    def roof(self, z, w=3.8, d=3.1, rise=.8, color=1, y=0):
        self.poly([(-w/2, y-d/2, z), (w/2, y-d/2, z), (0, y-d/2, z+rise),
                   (-w/2, y+d/2, z), (w/2, y+d/2, z), (0, y+d/2, z+rise)],
                  [(0, 2, 1), (3, 4, 5), (0, 1, 4, 3), (0, 3, 5, 2), (1, 2, 5, 4)], color)

    def arch(self, z, w=3.8, d=3.2, rise=1.5, color=1):
        points = []
        for y in (-d/2, d/2):
            points.extend((w/2 * math.cos(i * math.pi/10), y,
                           z + rise * math.sin(i * math.pi/10)) for i in range(11))
        faces = [tuple(range(11)), tuple(reversed(range(11, 22)))]
        faces.extend((i, i+11, i+12, i+1) for i in range(10))
        self.poly(points, faces, color)

    def base(self, w=3.8, d=3.2):
        self.box((0, 0, .14), (w, d, .28), 2)
        self.box((0, -d/2 + .08, .29), (w*.85, .1, .07), 1)

    def facade(self, z=1.15, y=-1.43, windows=2, width=3.2, door_x=0):
        self.box((door_x, y, .85), (.58, .09, 1.25), 4)
        self.box((door_x+.17, y-.055, .85), (.045, .025, .25), 3)
        self.box((door_x, y-.05, 1.55), (.7, .045, .09), 3)
        for i in range(windows):
            x = (-1 if i % 2 == 0 else 1) * (width / 2 - .47)
            h = z + (i // 2) * .95
            self.box((x, y, h), (.68, .10, .5), 2)
            self.box((x, y-.06, h), (.52, .04, .33), 3)
            self.box((x, y-.085, h), (.035, .02, .34), 0)

    def ribs(self, z, d=2.9, w=3.6, count=5):
        for i in range(count):
            self.box((-w/2 + .2 + (w-.4) * i/max(1, count-1), 0, z), (.06, d, .06), 2)

    def solar(self, p=(.75, .1, 2.8)):
        x, y, z = p
        self.box((x, y, z), (1.4, 1.5, .1), 2)
        for i in range(3):
            for j in range(3):
                self.box((x-.45+i*.45, y-.48+j*.48, z+.065), (.39, .42, .03), 3)

    def tank(self, x=0, y=0, z=1.7, radius=.7, height=2):
        self.cylinder((x, y, z), radius, height, 0)
        for h in (-height*.4, height*.4):
            self.cylinder((x, y, z+h), radius*1.04, .12, 1)
        self.cylinder((x, y, z+height/2+.12), radius, .24, 2, top=radius*.7)

    def crops(self, x=0, y=0, z=.6):
        self.box((x, y, z-.2), (1, 1.8, .35), 0)
        self.box((x, y, z), (.88, 1.65, .10), 5)
        for a in (-.25, .25):
            for b in (-.55, 0, .55):
                self.cylinder((x+a, y+b, z+.18), .13, .35, 1, top=.015, sides=5)


def home(m, village, variant):
    m.base()
    if village == 0:
        if variant == 0:  # Capsule with a curved roof and external service tank.
            m.box((0, 0, 1), (3.3, 2.6, 1.6))
            m.arch(1.8, 3.5, 2.8, .8)
            m.tank(1.5, .8, .9, .28, 1.2)
        elif variant == 1:  # Split-height pilot quarters.
            m.box((-.65, 0, 1.2), (2, 2.7, 1.9))
            m.box((.95, .3, 1.65), (1.2, 2.1, 2.8))
            m.box((-.6, 0, 2.2), (2.2, 2.9, .18), 1)
            m.solar((.8, .2, 3.1))
        else:  # Salvaged field cabin on skids.
            m.box((0, 0, 1.1), (3.3, 2.6, 1.5))
            m.roof(1.9, 3.6, 2.9, .45)
            for x in (-1.6, 1.6):
                m.box((x, 0, 1.05), (.12, 2.7, 1.7), 2)
            m.cylinder((1, .6, 2.7), .08, 1, 2)
    elif village == 1:
        if variant == 0:  # Two-storey terrace with balcony.
            m.box((0, .1, 1.65), (3.3, 2.6, 2.7))
            m.box((0, .1, 3.07), (3.6, 2.85, .16), 1)
            m.box((0, -1.4, 1.9), (2.8, .5, .13), 1)
            for x in (-1.3, 0, 1.3):
                m.beam((x, -1.62, 1.96), (x, -1.62, 2.35), .035)
            m.beam((-1.3, -1.62, 2.35), (1.3, -1.62, 2.35), .04)
        elif variant == 1:  # Courtyard L plan, no solid courtyard roof.
            m.box((-.95, 0, 1.3), (1.2, 2.7, 2))
            m.box((.65, .7, 1.1), (2.1, 1.3, 1.6))
            m.box((-.95, 0, 2.35), (1.4, 2.85, .13), 1)
            m.box((.65, .7, 1.95), (2.25, 1.45, .13), 1)
            m.crops(.65, -.6, .55)
        else:  # Offset apartment with roof water heater.
            m.box((0, 0, 1.5), (3.3, 2.7, 2.4))
            m.box((-.45, .3, 2.95), (2.25, 2, .6))
            m.tank(.9, .45, 3.2, .32, .7)
            m.box((0, -1.48, 1.9), (3.4, .4, .12), 1)
    elif village == 2:
        if variant == 0:
            m.box((0, 0, 1.2), (3.2, 2.65, 1.8))
            m.roof(2.1, 3.6, 2.95, 1.1)
            m.solar((.65, .4, 2.65))
        elif variant == 1:  # Octagonal silo home, distinctive cylindrical outline.
            m.cylinder((0, .1, 1.45), 1.45, 2.3, 0, sides=8)
            m.cylinder((0, .1, 2.9), 1.6, .6, 1, top=.25, sides=8)
            m.box((0, -1.4, 1.4), (1.1, .5, .15), 1)
        else:  # Grower's cottage and attached cold frame.
            m.box((-.7, .1, 1.3), (1.8, 2.5, 2))
            m.roof(2.3, 3.4, 2.8, .6)
            m.crops(.95, .1, .65)
            m.box((.95, .1, 1.3), (1.1, 2, .12), 3)
            m.tank(-1.4, .9, 2.8, .23, .8)
    elif village == 3:
        m.box((0, 0, 1.15), (3.3, 2.65, 1.7), 0)
        m.ribs(2.04)
        for x in (-1.5, 1.5):
            m.box((x, -1.35, 1.15), (.12, .1, 1.6), 1)
        if variant == 1:  # Cantilevered stacked container home.
            m.box((-.35, .2, 2.75), (2.5, 2.4, 1.45), 1)
            m.box((-.35, -1.04, 2.8), (1.65, .07, .45), 3)
            m.ribs(3.5, 2.5, 2.5)
        elif variant == 2:  # Dock loft with hoist and slatted canopy.
            m.box((.8, .6, 2.6), (1.5, 1.5, 1.2))
            for x in (-1.5, 1.5):
                m.beam((x, -1.5, .3), (x, -1.5, 2.25), .06, 1)
            m.box((0, -1.2, 2.25), (3.3, .7, .12), 1)
            m.cylinder((1.1, .4, 3.5), .14, .6, 2)
        else:
            m.solar((0, .3, 2.2))
            m.box((-1.05, -1.45, .7), (.5, .4, .8), 1)
    else:
        if variant == 0:  # Reinforced low bunker.
            m.box((0, 0, 1.2), (3.2, 2.6, 1.8))
            m.roof(2.1, 3.6, 2.9, .5, 2)
            for x in (-1.55, 1.55):
                m.box((x, 0, 1.15), (.3, 2.8, 2.1), 2)
        elif variant == 1:  # Tall narrow technician's lodge.
            m.box((0, .15, 1.9), (2.3, 2.4, 3.2))
            m.box((0, .15, 3.6), (2.65, 2.75, .24), 2)
            m.cylinder((.75, .6, 4.1), .09, .85, 1)
            m.box((0, -1.12, 2.6), (1.8, .08, .18), 3)
        else:
            m.cylinder((0, 0, 1.45), 1.5, 2.3, 2, sides=6)
            m.box((0, 0, 2.7), (2.9, 2.4, .2), 1)
            for x in (-.7, .7):
                m.box((x, .6, 3.05), (.35, .7, .6), 0)
            m.beam((0, .2, 2.8), (0, .2, 3.9), .06, 3)
    if village == 1 and variant == 1:
        # The entrance belongs to the occupied wing, rather than floating in the courtyard.
        m.facade(windows=0, y=-1.39, door_x=-.95)
        m.box((.7, .01, 1.15), (.85, .08, .45), 3)
        m.box((-.95, -1.5, .23), (.9, .35, .18), 0)
    else:
        if (village == 2 and variant == 1) or (village == 4 and variant == 2):
            # A flat vestibule joins the entrance and windows to the polygonal shell.
            m.box((0, -1.1, 1.1), (2.95, .55, 1.6), 0 if village == 2 else 2)
        m.facade(windows=4 if village == 1 and variant == 0 else 2)
        m.box((0, -1.56, .23), (1, .35, .18), 0)


def civic(m, village, variant):
    m.base()
    if village == 0:
        if variant == 0:  # Hangar, ribbed barrel vault and segmented loading door.
            m.box((0, .1, 1), (3.5, 2.9, 1.5))
            m.arch(1.75, 3.8, 3.2, 1.4)
            m.box((0, -1.54, 1.2), (2.65, .08, 1.8), 2)
            for z in (.55, .9, 1.25, 1.6, 1.95):
                m.box((0, -1.6, z), (2.55, .04, .035), 0)
            for x in (-1.6, 1.6):
                m.box((x, -1.57, 1.1), (.15, .1, 1.7), 1)
        elif variant == 1:
            for x in (-.85, .85):
                m.tank(x, .25, 1.6, .7, 2.2)
            m.beam((-.85, -.5, 1.2), (.85, -.5, 1.2), .13, 1)
            m.box((0, -1.15, .8), (1, .5, 1), 2)
        else:
            m.box((0, 0, 1.1), (3.3, 2.6, 1.6))
            m.facade()
            m.cylinder((0, .45, 2.6), .12, 1.8, 2)
            m.cylinder((0, .45, 3.5), .85, .25, 0, top=.6, axis=(0, -.55, 1))
            m.solar((1, 0, 2.15))
    elif village == 1:
        if variant == 0:  # Water tower, four supports, ladder and external pipes.
            for x in (-.8, .8):
                for y in (-.7, .7):
                    m.beam((x, y, .25), (x, y, 2.2), .12)
            m.tank(0, 0, 2.85, 1.2, 1.75)
            m.beam((-1.3, -.5, .3), (-1.3, -.5, 2.7), .09, 1)
            for z in (.6, .95, 1.3, 1.65, 2, 2.35):
                m.beam((-1.45, -.7, z), (-1, -.7, z), .035)
        elif variant == 1:
            m.box((0, .1, 1.35), (3.4, 2.7, 2.1))
            m.box((0, .1, 2.5), (3.65, 2.9, .2), 1)
            m.facade()
            m.box((.95, -1.36, 1.9), (.5, .08, .17), 3)
            m.box((.95, -1.36, 1.9), (.17, .08, .5), 3)
        else:
            m.box((0, .2, 1.3), (3.3, 2.5, 2))
            m.roof(2.3, 3.7, 2.9, .8)
            m.facade()
            m.box((0, -1.6, 1.9), (2, .65, .13), 1)
            for x in (-.9, .9):
                m.beam((x, -1.7, .3), (x, -1.7, 1.9), .07)
    elif village == 2:
        if variant == 0:  # Greenhouse, opaque blue glazing and clearly visible frame ribs.
            m.box((0, 0, 1.05), (3.25, 2.65, 1.5), 3)
            m.roof(1.8, 3.4, 2.8, 1.05, 3)
            for y in (-1.42, -.7, 0, .7, 1.42):
                for x in (-1.65, 1.65):
                    m.beam((x, y, .3), (x, y, 1.8), .055, 0)
                    m.beam((x, y, 1.8), (0, y, 2.85), .055, 0)
            m.facade(y=-1.45, windows=0)
            m.box((0, 0, .45), (2.9, 2.4, .2), 1)
        elif variant == 1:
            m.box((-.45, 0, 1.2), (2.4, 2.7, 1.8))
            m.roof(2.1, 2.7, 3, .65)
            m.tank(1.15, .35, 1.6, .52, 2.4)
            m.facade()
        else:  # Wind driven irrigation mill.
            m.cylinder((0, 0, 1.6), 1, 2.6, 0, top=.65, sides=8)
            m.cylinder((0, 0, 3), .8, .35, 1, top=.15, sides=8)
            for i in range(4):
                a = i*math.pi/2
                end = (1.5*math.cos(a), -1.15, 2.9+1.5*math.sin(a))
                m.beam((0, -1.15, 2.9), end, .07, 2)
                m.box(end, (.55, .12, .55), 1)
    elif village == 3:
        if variant == 0:
            m.box((0, .1, 1.5), (3.4, 2.8, 2.4))
            m.roof(2.7, 3.7, 3.05, .4, 2)
            m.box((0, -1.36, 1.3), (2, .1, 1.8), 4)
            for x in (-1.4, 1.4):
                m.box((x, -1.42, 1.5), (.17, .08, 2.2), 1)
            for z in (.6, 1, 1.4, 1.8):
                m.box((0, -1.43, z), (1.9, .035, .04), 0)
        elif variant == 1:  # Gantry crane, braced legs, hoist, suspended spreader.
            for x in (-1.5, 1.5):
                for y in (-1, 1):
                    m.box((x, y, 1.75), (.22, .22, 3), 1)
                m.beam((x, -1, .4), (x, 1, 3.1), .07)
                m.box((x, 0, .4), (.5, 2.8, .22), 2)
            m.box((0, 0, 3.3), (3.6, 2.4, .3), 1)
            m.box((.3, 0, 3), (.65, .65, .35), 2)
            m.beam((.3, 0, 2.9), (.3, 0, 1.5), .04)
            m.box((.3, 0, 1.45), (1.5, .7, .12), 1)
            m.box((.3, 0, .7), (1.3, .9, .7), 0)
        else:
            m.box((0, .4, 1.1), (3.2, 2, 1.6))
            m.box((0, -.6, 2.1), (3.7, 1.9, .15), 1)
            for x in (-1.6, 1.6):
                m.beam((x, -1.35, .3), (x, -1.35, 2.1), .065)
            for x in (-.95, 0, .95):
                m.box((x, -1.1, .7), (.8, .65, .65), 2)
                m.box((x, -1.1, 1.06), (.65, .5, .08), 1)
    else:
        if variant == 0:
            m.box((0, 0, 1.25), (3.2, 2.7, 1.9), 2)
            m.box((0, .25, 2.8), (2.3, 2.2, 1.2))
            m.box((0, -1, 2.85), (2, .1, .55), 3)
            m.cylinder((0, .25, 3.85), .8, .9, 2, top=.35, sides=6)
            for x in (-1.4, 1.4):
                m.box((x, .1, 2.05), (.24, 2.85, 3.5), 1)
        elif variant == 1:
            m.box((0, 0, 1.65), (3.3, 2.7, 2.7), 2)
            for x in (-1.2, -.6, 0, .6, 1.2):
                m.box((x, -.1, 2.1), (.18, 2.9, 3.5), 0)
            m.box((0, -1.6, 2.1), (2.7, .08, .12), 1)
            m.facade(windows=0)
        else:  # Signal pylon with a split crown, no repeated generic spire.
            m.cylinder((0, 0, 1.4), 1, 2.2, 2, top=.7, sides=6)
            for x in (-.65, .65):
                m.box((x, 0, 3.1), (.35, .9, 2.7), 0)
                m.box((x, -.48, 3.25), (.16, .07, 1.7), 1)
            m.box((0, 0, 2.4), (1.4, .6, .2), 3)
            m.cylinder((0, 0, 2.9), .25, .8, 3, top=.1, sides=6)


def water_station(m):# Twin tanks, pump house, front work console and a small power conversion cabinet.
    m.box((0, .66, 1.48), (1.55, 2.42, 2.42), 0)
    m.box((0, .65, 2.75), (1.86, 2.56, .22), 1)
    m.box((0, -.57, 1.34), (1.15, .10, 1.8), 4)
    m.box((0, -.65, 2.39), (.93, .08, .24), 3)
    for x in (-1.61, 1.61):
        m.beam((x, .71, .29), (x, .71, .49), .70, 2)
        m.beam((x, .71, .49), (x, .71, 2.74), .67, 0, 16)
        m.beam((x, .71, 2.74), (x, .71, 2.93), .60, 2)
        for z in (.72, 1.78, 2.48):
            m.beam((x, .71, z), (x, .71, z+.12), .70, 1, 16)
        m.beam((x, .72, 2.85), (x, .72, 3.40), .16, 2)
        m.beam((x, .15, 1.05), (x, -1.43, 1.05), .12, 1)
        m.beam((x, -1.43, 1.05), (0, -1.43, 1.05), .12, 1)
    m.beam((0, -1.55, 1.05), (0, -1.81, 1.05), .30, 3)
    m.box((-.95, -1.39, .67), (.65, .78, .75), 2)
    m.box((.95, -1.39, .67), (.72, .82, .75), 2)
    for x in (-.95, .95):
        m.box((x, -1.81, .83), (.43, .06, .22), 3)
    m.box((.58, 1.40, 3.07), (.61, .69, .51), 2)
    m.box((.58, 1.40, 3.54), (.39, .46, .43), 1)


def irrigation_center(m):
    # Tall glazed seedling house and four tray runs with an exposed irrigation manifold.
    m.box((0, 1.0, 1.05), (4.30, 1.88, 1.54), 3)
    m.roof(1.84, 4.34, 1.88, 1.41, 3, y=1.0)
    for y in (.08, .70, 1.32, 1.94):
        for x in (-2.17, 2.17):
            m.beam((x, y, .28), (x, y, 1.81), .047, 0, 6)
            m.beam((x, y, 1.81), (0, y, 3.25), .052, 0, 6)
    m.box((0, .036, 1.11), (.82, .13, 1.58), 4)
    m.box((0, -.039, 1.48), (.59, .05, .47), 3)
    for x in (-1.74, -.60, .60, 1.74):
        m.box((x, -.84, .48), (.98, 1.43, .38), 0)
        m.box((x, -.84, .70), (.86, 1.32, .10), 5)
        for dx in (-.21, .21):
            for y in (-1.28, -.85, -.42):
                m.beam((x+dx, y, .73), (x+dx, y, .91), .10, 1, 5)
        m.beam((x, -.95, .49), (x, -1.74, .49), .055, 1, 8)
    m.beam((-1.86, -1.74, .49), (1.86, -1.74, .49), .075, 1, 8)
    m.box((0, -1.48, .73), (.47, .55, .89), 2)
    m.box((0, -1.78, .92), (.31, .065, .30), 3)


def cargo_hub(m):
    # Repair bay and open freight transfer line beneath the same gantry.
    m.box((-1.30, .65, 1.54), (1.90, 2.50, 2.52), 2)
    m.box((-1.30, -.65, 1.42), (1.51, .10, 2), 4)
    for z in (.63, 1.03, 1.43, 1.83, 2.23):
        m.box((-1.30, -.72, z), (1.39, .06, .052), 0)
    for x in (-2.15, -.45, 2.16):
        for y in (-1.62, 1.62):
            m.box((x, y, 1.64), (.24, .25, 2.72), 1)
    m.box((0, .04, 3.14), (4.72, 3.64, .28), 1)
    m.box((0, .04, 3.36), (4.36, 3.32, .16), 2)
    m.box((1.0, .06, .57), (1.76, 3.57, .55), 0)
    for y in (-1.58, -1.18, -.78, -.38, .02, .42, .82, 1.22, 1.62):
        m.beam((.29, y, .89), (1.71, y, .89), .11, 2, 8)
    m.box((1.00, .69, 1.24), (1.17, .87, .56), 5)
    m.box((1.00, .70, 2.78), (.54, .70, .43), 2)
    m.beam((1, .7, 1.67), (1, .7, 2.60), .055, 4, 8)
    m.box((1.00, .70, 1.67), (1.27, .49, .15), 1)
    m.box((-.90, -1.46, .72), (1.02, .58, .85), 2)
    m.box((-.86, -1.77, .98), (.68, .08, .24), 3)
    m.box((-.86, -1.44, 1.24), (.81, .47, .19), 0)


HOME_NAMES = [
    ["CrewCapsule", "PilotDuplex", "FieldCabin"],
    ["BalconyTerrace", "CourtyardHome", "SolarApartment"],
    ["GabledCottage", "SiloLodge", "GrowerHouse"],
    ["DockContainer", "StackedQuarters", "DockLoft"],
    ["BunkerHome", "TechnicianLodge", "RelayQuarters"],
]
CIVIC_NAMES = [
    ["MaintenanceHangar", "FuelDepot", "FlightOffice"],
    ["WaterTower", "Clinic", "CommunityHall"],
    ["Greenhouse", "SeedBank", "IrrigationMill"],
    ["Warehouse", "CargoCrane", "TradeExchange"],
    ["GridControl", "SignalArchive", "TrackingBeacon"],
]


def main():
    # Background --factory-startup only; this never touches an open artist session.
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    material = bpy.data.materials.new("Village_VertexColor")
    material.use_nodes = True
    shader = next(n for n in material.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    shader.inputs["Roughness"].default_value = .76
    vertex = material.node_tree.nodes.new("ShaderNodeVertexColor")
    vertex.layer_name = "Color"
    material.node_tree.links.new(vertex.outputs["Color"], shader.inputs["Base Color"])
    catalog = json.loads((ART / "Data/asset_catalog.json").read_text(encoding="utf-8"))
    bindings_path = ROOT / "SimpleGame/Resources/LowPolyBindings.json"
    bindings = json.loads(bindings_path.read_text(encoding="utf-8"))
    records = []
    for village, (theme, label, *palette) in enumerate(PALETTES):
        for group, names, builder in [("Home", HOME_NAMES[village], home),
                                       ("Civic", CIVIC_NAMES[village], civic)]:
            ids = []
            for variant, name in enumerate(names):
                mesh = Mesh(palette)
                builder(mesh, village, variant)
                asset_id = f"SM_ELY_VLG_{theme}_{name}"
                record = export(mesh, asset_id, material, village*9, variant*5 + (0 if group == "Home" else 19))
                record.update(category="ENV_ELY", label_ko=f"{label} {name}")
                records.append(record)
                ids.append(asset_id)
                if group == "Civic":
                    bindings["bindings"][f"Village.{theme}.{name}"] = {"assets": [asset_id], "fit_footprint": True}
            if group == "Home":
                # Explicit per-house selection in C++ avoids position hash clusters.
                for variant, asset_id in enumerate(ids):
                    bindings["bindings"][f"Village.{theme}.Home{variant}"] = {"assets": [asset_id], "fit_footprint": True}
    facilities = [
        ("WaterPump", "제7 주거구역 공동 급수·전력소", water_station),
        ("IrrigationBed", "정원 마을 관개·수경 재배 시설", irrigation_center),
        ("CargoTerminal", "흑항 화물 전송·정비 거점", cargo_hub),
    ]
    for index, (name, label, build) in enumerate(facilities):
        mesh = Mesh(PALETTES[index+1][2:])
        mesh.base(FACILITY_WIDTH, FACILITY_DEPTH)
        build(mesh)
        asset_id = f"SM_ELY_VLG_Facility_{name}"
        record = export(mesh, asset_id, material, index*9, 38)
        record.update(category="ENV_ELY", label_ko=label)
        records.append(record)
        bindings["bindings"][f"Facility.{name}"] = {"assets": [asset_id], "fit_footprint": True}
    ids = {row["asset_id"] for row in records}
    catalog["assets"] = [r for r in catalog["assets"] if r["asset_id"] not in ids] + records
    (ART / "Data/asset_catalog.json").write_text(json.dumps(catalog, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    bindings_path.write_text(json.dumps(bindings, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    (ART / "Data/village_architecture.json").write_text(json.dumps({
        "schema_version": "1.0.0", "generator": "Tools/BuildVillageArchitecture.py",
        "license": "Original project geometry", "assets": records,
        "themes": [{"village": i, "theme": p[0], "label": p[1], "home_types": HOME_NAMES[i],
                    "landmarks": CIVIC_NAMES[i]} for i, p in enumerate(PALETTES)],
        "rendering": "Opaque vertex colors; one mesh and one material per GLB",
    }, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE / "ElysiumVillageArchitecture.blend"))
    print(f"ARCHITECTURE COMPLETE: {len(records)} meshes, {sum(r['triangles'] for r in records)} triangles", flush=True)


def export(mesh, asset_id, material, x, y):
    data = bpy.data.meshes.new(asset_id)
    data.from_pydata(mesh.vertices, [], mesh.faces)
    data.update()
    colors = data.color_attributes.new(name="Color", type="FLOAT_COLOR", domain="CORNER")
    for polygon, color in zip(data.polygons, mesh.colors):
        for loop in polygon.loop_indices:
            colors.data[loop].color = color
    data.color_attributes.active_color = colors
    obj = bpy.data.objects.new(asset_id, data)
    bpy.context.collection.objects.link(obj)
    data.materials.append(material)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    # Ground-centered origin, including asymmetric rooftops; footprint fit stays conservative.
    data.calc_loop_triangles()
    bounds = [[min(v[i] for v in mesh.vertices) for i in range(3)],
              [max(v[i] for v in mesh.vertices) for i in range(3)]]
    assert abs(bounds[0][2]) < .00001, (asset_id, bounds)
    if "_Facility_" in asset_id:
        for axis, extent in enumerate((FACILITY_WIDTH, FACILITY_DEPTH)):
            assert abs(max(abs(row[axis]) for row in bounds) - extent / 2) < .00001
    bpy.ops.export_scene.gltf(filepath=str(DEST / f"{asset_id}.glb"), export_format="GLB",
                              use_selection=True, export_yup=True, export_animations=False,
                              export_cameras=False, export_lights=False)
    obj.location = (x, y, 0)
    return {"asset_id": asset_id, "mesh_name": asset_id,
            "file": f"Meshes/ELY/Villages/{asset_id}.glb", "vertices": len(data.vertices),
            "triangles": len(data.loop_triangles), "bounds_blender": bounds,
            "materials": [material.name]}


if __name__ == "__main__":
    main()
