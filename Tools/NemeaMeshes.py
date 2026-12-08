"""Mesh and rig recipes for the original Nemea asset pack. Coordinates are Blender metres."""
import math

import bmesh
import bpy
from mathutils import Vector


class Kit:
    def __init__(self, materials):
        self.materials = materials
        self.vertices, self.faces = [], []
        self.surfaces, self.smooth, self.weights = [], [], []

    def add(self, points, faces, mat, joint="root", smooth=False):
        start = len(self.vertices)
        self.vertices.extend(tuple(v) for v in points)
        self.weights.extend([joint] * len(points))
        self.faces.extend(tuple(start+i for i in face) for face in faces)
        self.surfaces.extend([mat] * len(faces))
        self.smooth.extend([smooth] * len(faces))

    def rings(self, loops, mat, joint, smooth=False, caps=True):
        size = len(loops[0])
        faces = []
        if caps:
            faces.extend((tuple(reversed(range(size))),
                          tuple(range((len(loops)-1)*size, len(loops)*size))))
        for row in range(len(loops)-1):
            faces.extend((row*size+i, row*size+(i+1)%size, (row+1)*size+(i+1)%size,
                          (row+1)*size+i) for i in range(size))
        self.add([v for loop in loops for v in loop], faces, mat, joint, smooth)

    def shell(self, at, layers, mat, joint="root"):
        """Octagonal shell with separately authored heights and chamfers."""
        x, y, z = at
        loops = []
        for height, width, depth, chamfer in layers:
            a, b = width/2, depth/2
            c = min(chamfer, a*.95, b*.95)
            corners = [(-a+c,-b),(a-c,-b),(a,-b+c),(a,b-c),(a-c,b),(-a+c,b),(-a,b-c),(-a,-b+c)]
            loops.append([(x+i, y+j, z+height) for i,j in corners])
        self.rings(loops, mat, joint)

    def box(self, at, size, mat, joint="root", bevel=.01):
        w, d, h = size
        bevel = min(bevel, w*.19, d*.19, h*.24)
        self.shell(at, [(-h/2,w-2*bevel,d-2*bevel,bevel),
                        (-h/2+bevel,w,d,bevel*1.6),(h/2-bevel,w,d,bevel*1.6),
                        (h/2,w-2*bevel,d-2*bevel,bevel)], mat, joint)

    def axis(self, a, b, radius, mat, joint="root", sides=12, end=None, rings=2, smooth=False):
        a, b = Vector(a), Vector(b)
        end = radius if end is None else end
        along = (b-a).normalized()
        u = along.cross(Vector((0, 0, 1)))
        if u.length < .001:
            u = along.cross(Vector((0, 1, 0)))
        u.normalize()
        v = along.cross(u)
        radials = [u*math.cos(i*math.tau/sides)+v*math.sin(i*math.tau/sides) for i in range(sides)]
        self.rings([[a.lerp(b,t)+d*(radius+(end-radius)*t) for d in radials]
                    for t in (i/(rings-1) for i in range(rings))], mat, joint, smooth)

    def ball(self, at, dimensions, mat, joint="root", sides=12, bands=7, smooth=False):
        x,y,z = at
        rx,ry,rz = (a/2 for a in dimensions)
        points = []
        for band in range(1,bands):
            phi = band*math.pi/bands
            points.extend((x+rx*math.sin(phi)*math.cos(i*math.tau/sides),
                           y+ry*math.sin(phi)*math.sin(i*math.tau/sides), z+rz*math.cos(phi))
                          for i in range(sides))
        top, bottom = len(points), len(points)+1
        points.extend(((x,y,z+rz),(x,y,z-rz)))
        faces = []
        for i in range(sides):
            j=(i+1)%sides
            faces.extend(((top,i,j),(bottom,(bands-2)*sides+j,(bands-2)*sides+i)))
            faces.extend((row*sides+j,row*sides+i,(row+1)*sides+i,(row+1)*sides+j)
                         for row in range(bands-2))
        self.add(points, faces, mat, joint, smooth)

    def arc(self, at, radius, band, thickness, start, end, mat, joint="root", steps=12, flat=False):
        x,y,z = at
        loops = []
        for i in range(steps+1):
            a=math.radians(start+(end-start)*i/steps)
            ring = [(r*math.cos(a),r*math.sin(a),offset)
                    for r,offset in ((radius-band/2,-thickness/2),(radius+band/2,-thickness/2),
                                     (radius+band/2,thickness/2),(radius-band/2,thickness/2))]
            loops.append([(x+a,y+b,z+c) if flat else (x+a,y+c,z+b) for a,b,c in ring])
        self.rings(loops, mat, joint)

    def armor_beam(self, a, b, width, mat, joint, sides=8):
        a,b=Vector(a),Vector(b)
        self.axis(a.lerp(b,.06),a.lerp(b,.94),width,mat,joint,sides,end=width*.81)

    def object(self, name, arm=None):
        mesh=bpy.data.meshes.new(name)
        mesh.from_pydata(self.vertices, [], self.faces)
        mesh.update()
        mats=list(dict.fromkeys(self.surfaces))
        for mat in mats:
            mesh.materials.append(self.materials[mat])
        for polygon, mat, smooth in zip(mesh.polygons,self.surfaces,self.smooth):
            polygon.material_index=mats.index(mat)
            polygon.use_smooth=smooth
        bm=bmesh.new()
        bm.from_mesh(mesh)
        bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces))
        bm.to_mesh(mesh)
        bm.free()
        uv=mesh.uv_layers.new(name="Surface UV")
        for poly in mesh.polygons:
            axis=max(range(3),key=lambda i:abs(poly.normal[i]))
            u,v=[i for i in range(3) if i!=axis]
            for loop in poly.loop_indices:
                co=mesh.vertices[mesh.loops[loop].vertex_index].co
                uv.data[loop].uv=(co[u]*1.35+.44,co[v]*1.35+.44)
        obj=bpy.data.objects.new(name,mesh)
        bpy.context.collection.objects.link(obj)
        if arm:
            groups={bone:obj.vertex_groups.new(name=bone) for bone in dict.fromkeys(self.weights)}
            for bone,group in groups.items():
                group.add([i for i,b in enumerate(self.weights) if b==bone],1,"REPLACE")
            obj.parent=arm
            obj.modifiers.new("Deform","ARMATURE").object=arm
        return obj


def limb(kit, name, hip, knee, ankle, foot_size, radius, body="body", metal="joint"):
    a,b,c = Vector(hip),Vector(knee),Vector(ankle)
    upper,lower,foot=[f"{name}.{part}" for part in ("upper","lower","foot")]
    kit.ball(a,(radius*2.15,)*3,metal,upper,12,6)
    kit.armor_beam(a,b,radius,"plum",upper)
    kit.ball(b,(radius*1.94,)*3,metal,lower,12,6)
    kit.armor_beam(b,c,radius*.69,"shell",lower)
    kit.axis(b+Vector((radius*.57,0,0)),c+Vector((radius*.57,0,0)),radius*.23,metal,lower,8)
    kit.box((c.x,c.y-foot_size[1]*.17,foot_size[2]/2),foot_size,"shell",foot,radius*.20)
    return [(upper,a,b,body),(lower,b,c,upper),(foot,c,c+Vector((0,-.12,0)),lower)]


def indicator(kit, at, size, parent, name="charge"):
    """The red plate starts recessed inside the housing and slides forward on cue."""
    x,y,z=at
    w,d,h=size
    kit.box((x,y+.066,z),(w+.10,d+.09,h+.09),"black",parent)
    kit.box(at,size,"amber",parent)
    origin=Vector((x,y+.055,z))
    kit.box(origin,size,"red",name)
    return (name,origin,origin+Vector((0,0,.1)),parent)


def shard(kit):
    parts=[]
    kit.shell((0,0,.20),[(0,.52,.75,.10),(.07,.65,.90,.15),(.19,.59,.81,.16),
                         (.30,.40,.57,.09)],"shell","body")
    for i,y in enumerate((-.23,.01,.23)):
        kit.box((0,y,.50-i*.015),(.47+i*.02,.19,.07),"plum","body",.018)
        kit.box((0,y+.06,.542-i*.015),(.21,.012,.008),"joint","body",.003)
    parts.append(indicator(kit,(0,-.426,.318),(.29,.035,.057),"body"))
    legs=[]
    for side in (-1,1):
        for i,y in enumerate((-.26,0,.26)):
            name=f"leg.{side}.{i}"
            pose=((side*.25,y,.35),(side*.43,y+(i-1)*.065,.26),
                  (side*.49,y+(i-1)*.09,.069))
            parts.extend(limb(kit,name,*pose,(.126,.161,.08),.055))
            legs.append((name,i%2*.5+(side==1)*.5))
        x=side*.16
        p=(x,-.415,.205)
        joint=f"clip.{side}"
        parts.append((joint,p,(x,-.555,.20),"body"))
        kit.armor_beam(p,(x*1.34,-.555,.16),.060,"joint",joint)
        kit.box((x*1.12,-.599,.163),(.15,.126,.09),"plum",joint)
        kit.armor_beam((x*1.18,-.62,.148),(x*.71,-.704,.145),.034,"steel",joint,5)
    return parts,legs


def gunner(kit):
    parts=[]
    kit.shell((0,0,.88),[(0,.32,.31,.046),(.13,.44,.35,.083),(.39,.49,.32,.08),
                         (.50,.40,.26,.05)],"shell","body")
    kit.box((0,-.165,1.256),(.21,.09,.39),"black","body")
    parts.append(indicator(kit,(0,-.221,1.273),(.088,.030,.262),"body"))
    for side in (-1,1):
        kit.box((side*.18,-.17,1.223),(.10,.053,.23),"plum","body")
    kit.box((.32,.025,1.147),(.18,.34,.25),"plum","body",.022)
    kit.box((.327,-.16,1.164),(.09,.037,.124),"steel","body")
    p=(-.32,0,1.165)
    parts.append(("cannon",p,(-.32,-.22,1.165),"body"))
    kit.box((-.32,-.13,1.165),(.202,.68,.207),"plum","cannon",.02)
    kit.box((-.32,-.400,1.166),(.173,.14,.165),"joint","cannon")
    kit.box((-.32,-.477,1.17),(.094,.018,.086),"black","cannon")
    kit.box((-.32,-.49,1.17),(.057,.01,.055),"amber","cannon")
    for y in (-.28,-.136,.008):
        kit.box((-.426,y,1.173),(.019,.058,.112),"steel","cannon",.007)
    legs=[]
    for side in (-1,1):
        name=f"leg.{side}"
        parts.extend(limb(kit,name,(side*.16,0,.91),(side*.202,.157,.488),
                          (side*.189,-.055,.09),(.20,.31,.083),.082))
        legs.append((name,.5 if side==1 else 0))
        kit.axis((side*.198,.142,.48),(side*.22,.184,.48),.071,"steel",f"{name}.lower",12)
    return parts,legs


TRACK_TREADS = 18
TRACK_LENGTH = 1.96 + .238 * math.tau


def track_pose(x, distance):
    distance %= TRACK_LENGTH
    half_turn = math.pi * .238
    if distance < .98:
        return Vector((x, -.49+distance, .498)), 0
    distance -= .98
    if distance < half_turn:
        a = distance / .238
        return Vector((x,.49+.238*math.sin(a),.26+.238*math.cos(a))), -a
    distance -= half_turn
    if distance < .98:
        return Vector((x,.49-distance,.022)), -math.pi
    a = (distance-.98)/.238
    return Vector((x,-.49-.238*math.sin(a),.26-.238*math.cos(a))), -math.pi-a


def track(kit, x):
    # A continuous capsule-shaped rubber belt, with individual steel treads.
    loop=[]
    for center,flip in ((-.49,0),(.49,180)):
        for i in range(13):
            angle=math.radians(flip+i*180/12)
            loop.append((center-.238*math.sin(angle),.26+.238*math.cos(angle)))
    points=[]
    for face_x,ratio in ((x-.132,1),(x+.132,1),(x+.135,.77),(x-.135,.77)):
        for y,z in loop:
            core=max(-.49,min(.49,y))
            points.append((face_x,core+(y-core)*ratio,.26+(z-.26)*ratio))
    n=len(loop)
    kit.add(points,[(j*n+i,j*n+(i+1)%n,((j+1)%4)*n+(i+1)%n,((j+1)%4)*n+i)
                    for j in range(4) for i in range(n)],"black","root")
    parts=[]
    for i,y in enumerate((-.49,0,.49)):
        name=f"drum.{x}.{i}"
        kit.axis((x-.143,y,.26),(x+.143,y,.26),.175,"joint",name,16)
        kit.axis((x-.155,y,.26),(x+.155,y,.26),.104,"steel",name,12)
        for slot in range(4):
            a=slot*math.pi/2
            kit.box((x+math.copysign(.16,x),y+math.cos(a)*.123,.26+math.sin(a)*.123),
                    (.028,.041,.041),"plum",name)
        parts.append((name,(x,y,.26),(x,y,.38),"root"))
    for i in range(TRACK_TREADS):
        name=f"tread.{x}.{i}"
        at,angle=track_pose(x,i*TRACK_LENGTH/TRACK_TREADS)
        start=len(kit.vertices)
        kit.box(at,(.269,.151,.035),"steel",name,.006)
        for j in range(start,len(kit.vertices)):
            dx,dy,dz=Vector(kit.vertices[j])-at
            kit.vertices[j]=tuple(at+Vector((dx,dy*math.cos(angle)-dz*math.sin(angle),
                                              dy*math.sin(angle)+dz*math.cos(angle))))
        parts.append((name,at,at+Vector((0,0,.10)),"root"))
    return parts


def ram(kit):
    parts=track(kit,-.54)+track(kit,.54)
    kit.shell((0,.035,.32),[(0,1.0,1.43,.15),(.13,1.14,1.49,.13),
                            (.43,.96,1.12,.11),(.53,.83,1.04,.13)],"plum","body")
    kit.box((0,.05,.87),(.72,.57,.16),"shell","body")
    for x in (-.315,.315):
        kit.axis((x,.465,.66),(x,.465,1.004),.113,"joint","body",16)
        kit.axis((x,.465,.89),(x,.465,1.056),.131,"steel","body",16)
        kit.box((x,.464,1.067),(.132,.125,.035),"plum","body")
    parts.append(("wedge",(0,-.49,.42),(0,-.66,.42),"body"))
    profile=[(-.826,.09),(-.787,.225),(-.52,.64),(-.462,.62),(-.507,.13)]
    vertices=[(x,y,z) for x in (-.66,.66) for y,z in profile]
    kit.add(vertices,[(0,1,2,3,4),(5,6,7,8,9),(0,5,6,1),(1,6,7,2),
                      (2,7,8,3),(3,8,9,4),(4,9,5,0)],"steel","wedge")
    for x in (-.26,0,.26):
        kit.axis((x,-.794,.231),(x,-.562,.583),.027,"black","wedge",8)
    parts.append(indicator(kit,(0,-.529,.762),(.27,.045,.087),"body"))
    return parts, []


def emitter(kit):
    parts=[]
    kit.axis((0,0,.46),(0,0,.66),.24,"shell","body",16)
    kit.axis((0,0,.55),(0,0,.76),.14,"amber","body",16)
    kit.axis((0,0,.69),(0,0,.88),.37,"joint","body",24)
    for i in range(3):
        angle=2*math.pi*i/3-math.pi/2
        x,y=math.cos(angle),math.sin(angle)
        name=f"leg.{i}"
        parts.extend(limb(kit,name,(.205*x,.205*y,.57),(.395*x,.395*y,.34),
                          (.52*x,.52*y,.09),(.175,.19,.078),.073))
        flap=f"sector.{i}"
        parts.append((flap,(.27*x,.27*y,.81),(.27*x,.27*y,.93),"body"))
        kit.arc((0,0,.876),.467,.189,.155,i*120-82,i*120+23,"plum",flap,12,flat=True)
        kit.arc((0,0,.962),.487,.022,.018,i*120-71,i*120-42,"steel",flap,7,flat=True)
    parts.append(("post",(0,0,.89),(0,0,1.12),"body"))
    kit.box((0,0,.996),(.26,.26,.243),"shell","post",.024)
    kit.box((0,0,1.125),(.166,.166,.083),"amber","post")
    parts.append(indicator(kit,(0,-.246,.619),(.177,.035,.079),"body"))
    return parts,[(f"leg.{i}",i/3) for i in range(3)]


def pico(kit):
    parts=[]
    kit.shell((0,0,.29),[(0,.48,.57,.089),(.06,.58,.67,.098),(.435,.58,.67,.088),
                         (.49,.46,.54,.07)],"ivory","body")
    kit.box((0,-.328,.59),(.468,.089,.16),"black","body",.024)
    kit.box((0,-.380,.59),(.136,.021,.076),"amber","body")
    for name,z,y,mat in (("warning",.59,-.326,"red"),("standby",.59,-.326,"teal")):
        parts.append((name,(0,y,z),(0,y,z+.115),"body"))
        kit.box((0,y,z),(.126,.017,.066) if name=="warning" else (.162,.017,.025),mat,name)
    for side in (-1,1):
        x=side*.337
        wheel=f"wheel.{side}"
        kit.axis((x-.08,0,.245),(x+.08,0,.245),.241,"black",wheel,24)
        kit.axis((x-.093,0,.245),(x+.093,0,.245),.172,"joint",wheel,16)
        kit.axis((x-.115,0,.245),(x+.115,0,.245),.070,"steel",wheel,10)
        for tooth in range(12):
            a=math.tau*tooth/12
            kit.box((x,math.cos(a)*.226,.245+math.sin(a)*.226),(.17,.046,.046),"joint",wheel)
        parts.append((wheel,(x,0,.245),(x,0,.345),"root"))
        arm=f"clamp.{side}"
        parts.append((arm,(side*.27,-.15,.49),(side*.32,-.39,.39),"body"))
        kit.armor_beam((side*.27,-.15,.49),(side*.33,-.41,.38),.049,"joint",arm)
        kit.box((side*.33,-.441,.38),(.16,.13,.071),"shell",arm)
        for toe in (-1,1):
            kit.box((side*.33+toe*.054,-.514,.374),(.035,.114,.046),"steel",arm)
    kit.axis((-.06,.320,.115),(.06,.320,.115),.114,"black","caster",16)
    parts.append(("caster",(0,.32,.115),(0,.32,.195),"root"))
    kit.axis((-.20,.15,.735),(-.20,.15,.886),.019,"joint","body",8)
    kit.ball((-.20,.15,.892),(.056,.056,.061),"amber","body",10,5)
    parts.append(("record_case",(0,.39,.60),(0,.39,.715),"body"))
    record_case(kit,"record_case",(0,.414,.632))
    return parts


def record_case(kit, joint="root", at=(0,0,.125)):
    x,y,z=at
    kit.box(at,(.392,.304,.25),"plum",joint,.030)
    kit.box((x,y,z+.119),(.367,.281,.038),"joint",joint)
    kit.box((x,y-.151,z+.047),(.13,.025,.072),"steel",joint)
    kit.box((x,y-.167,z+.052),(.070,.015,.024),"teal",joint)
    for side in (-1,1):
        kit.box((x+side*.125,y,z+.144),(.044,.235,.02),"shell",joint)


def props(kit, kind):
    if kind=="RecordCase":
        record_case(kit)
    elif kind=="RecordModule":
        kit.box((0,0,.037),(.159,.248,.074),"plum")
        kit.box((0,-.016,.078),(.097,.142,.025),"shell")
        for x in (-.048,0,.048):
            kit.box((x,-.120,.071),(.027,.034,.018),"teal")
    elif kind=="ArinPad":
        kit.box((0,0,.036),(.308,.217,.072),"shell")
        kit.box((0,0,.074),(.264,.168,.022),"black")
        kit.box((0,-.008,.088),(.217,.125,.008),"teal")
        kit.box((.082,.065,.089),(.040,.016,.008),"amber")
    elif kind=="RookTool":
        kit.box((0,.006,.042),(.094,.251,.084),"joint")
        kit.box((0,.025,.087),(.073,.117,.022),"ochre")
        kit.axis((0,-.185,.049),(0,-.097,.049),.023,"steel")
        kit.box((0,-.188,.055),(.138,.080,.081),"shell")
        for side in (-1,1):
            kit.box((side*.052,-.235,.052),(.033,.082,.065),"steel")


def terminal(kit):
    kit.shell((0,0,0),[(0,.74,.71,.12),(.12,.81,.77,.14),(.24,.75,.72,.13),
                       (.74,.58,.51,.1),(.83,.7,.60,.11)],"shell")
    kit.box((0,-.284,.53),(.27,.047,.26),"black")
    kit.box((0,-.315,.552),(.176,.016,.054),"red")
    parts=[]
    for i in range(3):
        a=math.radians(i*120+88)
        pos=(.356*math.cos(a),0,1.27+.356*math.sin(a))
        bone=f"ring.{i}"
        parts.append((bone,pos,(pos[0],0,pos[2]+.1),"root"))
        kit.arc((0,0,1.27),.413,.16,.123,i*120+35,i*120+137,"plum",bone,20)
        kit.arc((0,-.077,1.27),.422,.038,.028,i*120+38,i*120+135,"steel",bone,18)
    kit.box((0,0,1.27),(.217,.195,.217),"black")
    kit.box((0,-.11,1.27),(.139,.032,.139),"red")
    kit.box((0,-.065,1.27),(.142,.036,.142),"teal","lens")
    parts.append(("lens",(0,-.065,1.27),(0,-.065,1.38),"root"))
    for side in (-1,1):
        p=(side*.18,-.075,1.26)
        bone=f"shutter.{side}"
        parts.append((bone,p,(p[0],p[1],1.38),"root"))
        kit.box(p,(.136,.105,.421),"joint",bone,.019)
    return parts


def boss(kit, bones, density):
    kit.shell((0,0,.70),[(0,1.23,2.02,.21),(.11,1.50,2.28,.29),
                         (.41,1.60,2.42,.29),(.51,1.42,2.18,.25)],"shell","chest")
    for x in (-.41,.41):
        kit.box((x,.11,1.235),(.469,1.45,.094),"plum","chest",.035)
        kit.box((x,.13,1.287),(.139,.49,.012),"joint","chest")
    kit.box((0,.12,1.24),(.425,.423,.092),"joint","chest",.025)
    for side in (-1,1):
        for i,y in enumerate((-.74,-.27,.19,.64)):
            kit.box((side*.72,y,1.16-i*.014),(.198,.34,.11),"plum","chest",.026)
            kit.box((side*.781,y+.027,1.218-i*.014),(.082,.188,.010),"steel","chest")
        for y in (-.42,-.16,.10,.36):
            kit.box((side*.762,y,.867),(.044,.136,.144),"black","chest")
            kit.box((side*.789,y,.867),(.017,.084,.061),"joint","chest")
    kit.box((0,-1.191,.949),(.719,.143,.407),"joint","chest",.051)
    kit.box((0,-1.269,.952),(.562,.046,.310),"black","chest",.031)
    part=indicator(kit,(0,-1.302,.951),(.322,.039,.226),"chest")
    for side in (-1,1):
        for z in (.858,1.039):
            kit.axis((side*.262,-1.315,z),(side*.262,-1.253,z),.027,"steel","chest",16)
    parts=[part,("port",(0,-.934,1.288),(0,-1.06,1.288),"chest")]
    for side in (-1,1):
        x=side*.316
        kit.box((x,-1.023,1.272),(.202,.354,.167),"plum","port",.025)
        for i in range(2):
            kit.axis((x+side*.053*i,-1.067,1.273),(x+side*.053*i,-1.264,1.273),
                     .042,"joint","port",24,end=.038)
            kit.axis((x+side*.053*i,-1.273,1.273),(x+side*.053*i,-1.259,1.273),
                     .024,"amber","port",16)
    for side,suffix in ((1,"L"),(-1,"R")):
        for prefix in ("fore","hind"):
            chain=[f"{prefix}_upper.{suffix}",f"{prefix}_lower.{suffix}"]
            if prefix=="hind":
                chain.append(f"hind_metatarsal.{suffix}")
            for i,name in enumerate(chain):
                bone=bones[name]
                a,b=bone.head_local,bone.tail_local
                radius=.162 if i==0 else .100 if i==1 else .070
                kit.ball(a,(radius*2.2,)*3,"joint",name,density,8,True)
                kit.axis(a.lerp(b,.09),a.lerp(b,.88),radius,"shell",name,20,
                         end=radius*.69,rings=3)
                out=Vector((side*radius*.80,0,0))
                kit.armor_beam(a.lerp(b,.19)+out,a.lerp(b,.95)+out,radius*.62,"plum",name,10)
                kit.axis(a.lerp(b,.23)-out,a.lerp(b,.96)-out,radius*.25,"steel",name,12)
                for t in (.28,.65):
                    mid=a.lerp(b,t)+out*1.35
                    kit.axis(mid,mid+Vector((side*.018,0,0)),radius*.20,"steel",name,10)
            foot=f"{prefix}_foot.{suffix}"
            x,y,z=bones[foot].head_local
            kit.shell((x,y-.088,0),[(0,.306,.333,.057),(.036,.328,.36,.056),
                                     (.109,.310,.347,.052),(.160,.226,.259,.05)],"joint",foot)
            for offset in (-.091,0,.091):
                kit.box((x+offset,y-.260,.041),(.084,.126,.082),"shell",foot,.013)
    for side,start,end in ((-1,103,245),(1,-67,77)):
        name=f"halo.{side}"
        base=(side*.209,.09,1.244)
        parts.append((name,base,(base[0],base[1],base[2]+.14),"chest"))
        kit.arc((0,.110,1.38),.249,.088,.135,start,end,"plum",name,53)
        kit.arc((0,.021,1.38),.255,.036,.051,start+3,end-3,"joint",name,49)
        kit.arc((0,-.012,1.38),.268,.017,.018,start+13,end-14,"amber",name,34)
        for i in range(5):
            a=math.radians(start+12+i*(end-start-24)/4)
            x,z=math.cos(a)*.272,1.38+math.sin(a)*.272
            kit.axis((x,-.020,z),(x,.013,z),.014,"steel",name,12)
    return parts
