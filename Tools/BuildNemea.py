"""Build the Nemea Blender sources and skinned GLBs using Blender 4.2 LTS."""
import argparse
from collections import defaultdict
import json
import math
from pathlib import Path
import random
import struct
import sys
import zlib

import bpy
from mathutils import Quaternion, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.dont_write_bytecode = True
from NemeaMeshes import (
    TRACK_LENGTH, TRACK_TREADS, Kit, boss, emitter, gunner, pico, props, ram, shard, terminal,
    track_pose,
)


ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / "SimpleGame/Resources/Art/LowPoly"
GLBS = ART / "Meshes/NEM"
SOURCES = ART / "Source/Nemea"
PREVIEWS = ART / "Previews"
RIGGED = ART / "Rigged/Meshes"
WORK = ROOT / "output/nemea"
FPS = 30


ASSETS = {
    "CH_NEM_Arin": ("아린", "Analyze"),
    "CH_NEM_Rook": ("로크", "Repair"),
    "CH_NEM_Pico": ("피코", "Deliver"),
    "BOSS_NEM_SealGuardian": ("봉쇄 수호자", "Shockwave"),
    "EN_NEM_ShardCrawler": ("파편 추적자", "Slash"),
    "EN_NEM_EchoGunner": ("잔향 사수", "Fire"),
    "EN_NEM_BreachRam": ("쇄도 파쇄기", "Charge"),
    "EN_NEM_SealEmitter": ("봉인 방출기", "Deploy"),
    "PROP_NEM_WardenTerminal": ("문지기 단말", "Unlock"),
    "PROP_NEM_ArinPad": ("아린의 분석 패드", None),
    "PROP_NEM_RookTool": ("로크의 수리 공구", None),
    "PROP_NEM_RecordCase": ("기록 상자", None),
    "PROP_NEM_RecordModule": ("기록 모듈", None),
}


def rgba(hex_value):
    def channel(v):
        return v/12.92 if v <= .04045 else ((v+.055)/1.055)**2.4
    return tuple(channel(int(hex_value[i:i+2],16)/255) for i in (0,2,4))+(1,)


def texture(size):
    """An original tileable, low-contrast mottled slate paint for the armor panels."""
    path=WORK/f"slate-{size}.png"
    if path.is_file():
        return path
    rng=random.Random(5361)
    phase=[math.sin(i*math.tau/size*7)+.75*math.cos(i*math.tau/size*17) for i in range(size)]
    def chunk(tag,data):
        return struct.pack(">I",len(data))+tag+data+struct.pack(">I",zlib.crc32(tag+data))
    pixels=[]
    for y in range(size):
        cross=math.sin(y*math.tau/size*11)*1.45
        row=bytearray(b"\0")
        for x in range(size):
            n=int(phase[(x+2*y)%size]*2.8+cross+rng.randrange(-2,3))
            row.extend((47+n,53+n,67+n))
        pixels.append(row)
    header=struct.pack(">IIBBBBB",size,size,8,2,0,0,0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",header)+
                     chunk(b"IDAT",zlib.compress(b"".join(pixels),5))+chunk(b"IEND",b""))
    return path


def material(name, color, emission=0):
    mat=bpy.data.materials.new(name)
    mat.diffuse_color=rgba(color)
    mat.use_nodes=True
    p=next(n for n in mat.node_tree.nodes if n.type=="BSDF_PRINCIPLED")
    p.inputs["Base Color"].default_value=mat.diffuse_color
    p.inputs["Roughness"].default_value=.74
    if emission:
        p.inputs["Emission Color"].default_value=mat.diffuse_color
        p.inputs["Emission Strength"].default_value=emission
    return mat


def palette(size):
    spec={"shell":"333949","black":"19202C","joint":"56677B","plum":"765669",
          "steel":"91A0AD","ivory":"DFD3B7","ochre":"AF784B","amber":"FFBA5D",
          "red":"FF4C48","teal":"81DCD6"}
    mats={key:material("Nemea "+key,color,.32 if key in {"amber","red","teal"} else 0)
          for key,color in spec.items()}
    mat=mats["shell"]
    node=mat.node_tree.nodes.new("ShaderNodeTexImage")
    node.image=bpy.data.images.load(str(texture(size)),check_existing=True)
    node.image.pack()
    shader=next(n for n in mat.node_tree.nodes if n.type=="BSDF_PRINCIPLED")
    mat.node_tree.links.new(node.outputs["Color"],shader.inputs["Base Color"])
    return mats


def select(objects, active):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active=active


def import_glb(path):
    before=set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=str(path))
    new=set(bpy.data.objects)-before
    arm=next((obj for obj in new if obj.type=="ARMATURE"),None)
    objects=[obj for obj in new if obj.type=="MESH" and obj.parent==arm and obj.data.materials]
    for obj in new-{arm,*objects}:
        bpy.data.objects.remove(obj,do_unlink=True)
    return arm,objects


def tracks(arm,names):
    data=arm.animation_data
    if data:
        data.action=None
        for track in list(data.nla_tracks):
            if track.name not in names:
                data.nla_tracks.remove(track)
            else:
                track.mute=True
    return set(t.name for t in data.nla_tracks) if data else set()


def append_bones(arm,rows):
    select([arm],arm)
    bpy.ops.object.mode_set(mode="EDIT")
    bones=arm.data.edit_bones
    for name,head,tail,parent in rows:
        bone=bones.new(name)
        bone.head,bone.tail=Vector(head),Vector(tail)
        if parent:
            bone.parent=bones[parent]
    bpy.ops.object.mode_set(mode="OBJECT")


def new_arm(name,rows):
    arm=bpy.data.objects.new(name+" Rig",bpy.data.armatures.new(name+" Skeleton"))
    bpy.context.collection.objects.link(arm)
    append_bones(arm,[("root",(0,0,0),(0,0,.2),None),*rows])
    return arm


def add_track(arm,name,frames,pose):
    """Each pose is authored from rest. Exported clip names match the gameplay handoff."""
    data=arm.animation_data_create()
    new=bpy.data.actions.new(f"{arm.name}_{name}")
    data.action=new
    for frame,value in frames:
        for b in arm.pose.bones:
            b.rotation_mode="QUATERNION"
            b.location=(0,0,0)
            b.rotation_quaternion=(1,0,0,0)
            b.scale=(1,1,1)
        pose(value)
        for b in arm.pose.bones:
            b.keyframe_insert("location",frame=frame,group=b.name)
            b.keyframe_insert("rotation_quaternion",frame=frame,group=b.name)
            b.keyframe_insert("scale",frame=frame,group=b.name)
    for curve in new.fcurves:
        for key in curve.keyframe_points:
            key.interpolation="LINEAR"
    data.action=None
    track=data.nla_tracks.new()
    track.name=name
    track.strips.new(name,1,new)
    track.mute=True
    for b in arm.pose.bones:
        b.location=(0,0,0)
        b.rotation_quaternion=(1,0,0,0)
        b.scale=(1,1,1)


def turn(arm,name,axis,radians):
    b=arm.pose.bones[name]
    local=b.bone.matrix_local.to_3x3().inverted()@Vector(axis)
    b.rotation_quaternion=Quaternion(local,radians)


def move(arm,name,delta):
    b=arm.pose.bones[name]
    b.location=b.bone.matrix_local.to_3x3().inverted()@Vector(delta)


def point(arm,b,position,direction,parent):
    rest=b.bone.matrix_local
    desired= rest.to_3x3().col[1].rotation_difference(direction.normalized()).to_matrix()
    transform=(desired@rest.to_3x3()).to_4x4()
    transform.translation=position
    b.matrix_basis=b.bone.convert_local_to_pose(transform,rest,parent_matrix=parent,
                                                parent_matrix_local=b.parent.bone.matrix_local,
                                                invert=True)
    return transform


def stride(arm,legs,t,distance,lift):
    """Two-link leg pose solving. Keep stance toes at the same height every cycle."""
    for name,offset in legs:
        upper,lower,foot=[arm.pose.bones[f"{name}.{p}"] for p in ("upper","lower","foot")]
        a,b,c=[v.bone.head_local for v in (upper,lower,foot)]
        phase=(t+offset)%1
        if phase<.62:
            step=distance*(phase/.62-.5)
            z=0
        else:
            p=(phase-.62)/.38
            step=distance*(.5-p)
            z=lift*math.sin(math.pi*p)
        target=c+Vector((0,step,z))
        v=target-a
        direction=v.normalized()
        l1,l2=(b-a).length,(c-b).length
        reach=min(v.length,l1+l2-.0002)
        endpoint=a+direction*reach
        along=(l1*l1-l2*l2+reach*reach)/(2*reach)
        bend=(b-a)-direction*((b-a).dot(direction))
        if bend.length<.0002:
            bend=direction.cross(Vector((1,0,0)))
        knee=a+direction*along+bend.normalized()*math.sqrt(max(0,l1*l1-along*along))
        p1=point(arm,upper,a,knee-a,upper.parent.bone.matrix_local)
        p2=point(arm,lower,knee,endpoint-knee,p1)
        point(arm,foot,endpoint,foot.bone.tail_local-c,p2)


def timeline(arm,name,duration,pose,cycle=True):
    steps=round(duration*FPS)
    add_track(arm,name,[(i+1,i/steps if i!=steps or not cycle else 0)
                        for i in range(steps+1)],pose)


def keyed(arm,name,values,pose):
    add_track(arm,name,list(values),pose)


def cast_animations(arm,kind,legs):
    def idle(t):
        for name,scale in (("post",.010),("lens",0),("body",.006)):
            if name in arm.pose.bones:
                move(arm,name,(0,0,scale*math.sin(t*math.tau)))
    def walk(t):
        if legs:
            step,lift=(.26,.083) if kind=="EchoGunner" else (.11,.041)
            stride(arm,legs,t,step,lift)
        for b in arm.pose.bones:
            if b.name.startswith(("wheel.","drum.")) or b.name=="caster":
                turn(arm,b.name,(1,0,0),math.tau*t)
            elif b.name.startswith("tread."):
                x,index=b.name.removeprefix("tread.").rsplit(".",1)
                base=int(index)*TRACK_LENGTH/TRACK_TREADS
                _,rest=track_pose(float(x),base)
                at,angle=track_pose(float(x),base+t*4*TRACK_LENGTH/TRACK_TREADS)
                move(arm,b.name,at-b.bone.head_local)
                turn(arm,b.name,(1,0,0),angle-rest)
    def flash(v):
        move(arm,"charge",(0,-.068*v,0))
    def tilt(v):
        turn(arm,"body",(1,0,0),v)
    def hit(v):
        move(arm,"body",(0,.031*v,0))
        tilt(-.13*v)
    def down(v):
        move(arm,"body",(0,0,-.10*v))
        tilt(.22*v)
        if "charge" in arm.pose.bones:
            flash(-v)
        if "dead" in arm.pose.bones:
            move(arm,"dead",(0,-.105*v,0))
    timeline(arm,"Idle",1.5,idle)
    timeline(arm,"Walk",.84,walk)
    if kind=="Pico":
        def deliver(v):
            for side in (-1,1):
                turn(arm,f"clamp.{side}",(1,0,0),-1.10*v)
            move(arm,"record_case",(0,-.025*v,.125*v))
        keyed(arm,"LiftClamps",((1,0),(11,1),(22,1),(28,0)),deliver)
        keyed(arm,"Deliver",((1,0),(17,1),(33,1),(45,0)),deliver)
        for name,bone in (("Standby","standby"),("Warning","warning")):
            keyed(arm,name,((1,1),(31,1)),lambda v,b=bone:move(arm,b,(0,-.068*v,0)))
        return
    keyed(arm,"Hit",((1,0),(4,1),(12,0)),hit)
    keyed(arm,"Death",((1,0),(7,.29),(23,1)),down)
    if kind=="ShardCrawler":
        def pinch(v):
            for side in (-1,1):
                turn(arm,f"clip.{side}",(0,0,1),side*v*.60)
            flash(max(v,0))
        keyed(arm,"SlashWindup",((1,0),(13,1)),pinch)
        keyed(arm,"Slash",((1,1),(5,-.52),(12,-.24),(22,0)),pinch)
    elif kind=="EchoGunner":
        def aim(v):
            turn(arm,"cannon",(1,0,0),-.24*abs(v))
            move(arm,"cannon",(0,max(0,-v)*.083,0))
            flash(abs(v))
        keyed(arm,"Aim",((1,0),(26,1)),aim)
        keyed(arm,"Fire",((1,1),(3,-1),(7,.8),(10,-.8),(14,.8),(17,-.7),(30,0)),aim)
    elif kind=="BreachRam":
        def prep(v):
            move(arm,"body",(0,0,-.073*v))
            turn(arm,"wedge",(1,0,0),.18*v)
            flash(v)
        keyed(arm,"Brace",((1,0),(31,1)),prep)
        timeline(arm,"Charge",.46,lambda t:(walk(t),prep(1)))
        keyed(arm,"Recover",((1,1),(16,.72),(42,0)),prep)
    else:
        def deploy(v):
            for i in range(3):
                angle=math.tau*i/3-math.pi/2
                move(arm,f"sector.{i}",(.111*math.cos(angle)*v,.111*math.sin(angle)*v,0))
                move(arm,f"leg.{i}.upper",(.045*math.cos(angle)*v,.045*math.sin(angle)*v,0))
            move(arm,"post",(0,0,.14*v))
            flash(v)
        keyed(arm,"Deploy",((1,0),(17,.45),(35,1)),deploy)
        keyed(arm,"Discharge",((1,1),(7,1.20),(12,.59),(35,0)),deploy)


def humanoid(name,mats):
    arin=name.endswith("Arin")
    ids=["BODY_001_Female" if arin else "BODY_000_Male",
         "HAIR_001_ShortBob" if arin else "HAIR_000_ShortCrop",
         "TOP_000_Civilian" if arin else "TOP_001_WorkJacket",
         "BOTTOM_000_Trousers" if arin else "BOTTOM_001_CargoPants","FOOTWEAR_001_WorkBoots"]
    colors={"skin":("BB8F77" if arin else "86523A"),"hair":("332A4F" if arin else "24222A"),
            "iris":("746A86" if arin else "593529"),"lip":("965F60" if arin else "774630"),
            "white":"ECE8DD","metal":"AAB4BC","dark":"303942"}
    mats.update({key:material(name+" "+key,value) for key,value in colors.items()})
    if not arin:
        mats["goggles"]=material("Rook orange safety glasses","E19A37")
    parts=[]
    arm=None
    for part_id in ids:
        source,meshes=import_glb(RIGGED/"NPC"/f"SM_NPC_{part_id}.glb")
        obj,=meshes
        if arm is None:
            arm=source
        else:
            # Only combine parts with the exact same bind transforms, not just bone names.
            for b in source.data.bones:
                ref=arm.data.bones[b.name]
                assert max(abs(b.matrix_local[i][j]-ref.matrix_local[i][j])
                           for i in range(4) for j in range(4))<.0001
            obj.parent=arm
            for modifier in obj.modifiers:
                if modifier.type=="ARMATURE":
                    modifier.object=arm
            bpy.data.objects.remove(source,do_unlink=True)
        part=part_id.split("_")[0]
        replace=dict(colors)
        replace["cloth"]={"TOP":"E3D9C3" if arin else "29474E",
                          "BOTTOM":"333F50" if arin else "29474E","FOOTWEAR":"4A5361"}.get(part,"333F50")
        replace["trim"]={"TOP":"A88C83" if arin else "647681",
                         "BOTTOM":"576374","FOOTWEAR":"28333B"}.get(part,"49545C")
        for i,mat in enumerate(obj.data.materials):
            role=mat.name.split(".")[0].removeprefix("M_NPC_")
            if role not in replace:
                continue
            obj.data.materials[i]=mats[role] if role in mats else material(f"{part} {role}",replace[role])
        parts.append(obj)
    arm.name=name+" Common Rig"
    reused=tracks(arm,{"Idle","Walk","Run","Turn_L_90","Turn_R_90"})
    assert {"Idle","Walk","Run"}<=reused
    amount=.905 if arin else .986
    k=Kit(mats)
    if arin:
        k.box((0,-.108,1.112),(.21,.20,.11),"ivory","neck")
        k.box((-.260,-.116,1.51),(.052,.048,.026),"steel","head",.005)
        k.box((-.267,.033,.757),(.129,.165,.198),"plum","pelvis",.02)
        k.box((-.267,-.030,.789),(.107,.050,.120),"shell","pelvis",.011)
        k.box((-.262,-.073,.717),(.059,.045,.129),"teal","pelvis",.008)
        for x in (-.163,.163):
            k.box((x,-.115,.943),(.129,.111,.327),"plum","spine",.028)
            k.box((x,-.104,.704),(.108,.115,.22),"plum","pelvis",.019)
        k.box((0,.112,.895),(.419,.106,.375),"plum","spine",.03)
    else:
        for zz,rows in ((1.61,(-.158,-.069,.029,.126)),(1.65,(-.102,-.008,.092))):
            for x in rows:
                for y in (-.090,.009,.105):
                    k.ball((x,y,zz),(.115,.115,.101),"hair","head",8,5)
        k.ball((0,-.210,1.312),(.239,.126,.092),"hair","head",12,6)
        k.box((0,-.212,1.577),(.390,.097,.057),"black","head")
        for x in (-.089,.089):
            k.box((x,-.261,1.577),(.140,.070,.089),"black","head",.019)
            k.box((x,-.300,1.577),(.113,.022,.066),"goggles","head",.011)
        for x in (-.161,.161):
            k.box((x,-.137,.963),(.173,.186,.263),"ochre","chest",.020)
            k.box((x,-.228,.94),(.113,.038,.125),"ochre","chest")
            k.box((x,-.131,.847),(.151,.151,.059),"plum","spine")
        k.box((0,.111,.98),(.417,.144,.211),"ochre","chest",.02)
        k.box((0,.165,.914),(.298,.152,.296),"shell","spine",.024)
        k.box((0,.24,.987),(.163,.025,.063),"amber","spine")
        k.box((.399,-.068,.843),(.154,.12,.139),"joint","forearm.L")
        k.box((-.253,.036,.692),(.162,.163,.215),"black","pelvis",.02)
    for side in (-1,1):
        hand="hand.L" if side==1 else "hand.R"
        k.ball((side*.464,-.008,.736),(.098,.14,.126),"joint" if arin else "black",hand,8,5)
    parts.append(k.object(name+" Tailored gear",arm))
    select(parts,parts[0])
    bpy.ops.object.join()
    mesh=bpy.context.object
    mesh.name=name
    # Import glTF parts at unit scale and scale the assembled rig with its original clips.
    arm.scale=(amount,)*3
    def work(t):
        lift=min(1,t*6,(1-t)*6)
        turn(arm,"head",(1,0,0),(.26 if arin else .13)*lift)
        if arin:
            # Left arm supports the pad while the right hand taps at a steady pace.
            turn(arm,"upper_arm.L",(1,0,0),-.33*lift)
            turn(arm,"forearm.L",(1,0,0),-.99*lift)
            turn(arm,"upper_arm.R",(1,0,0),-.41*lift)
            turn(arm,"forearm.R",(1,0,0),-(.92+math.sin(t*math.tau*4)*.13)*lift)
        else:
            # Braced left elbow and a short twist at the right wrist for the folding tool.
            tighten=math.sin(t*math.tau*2)
            turn(arm,"spine",(1,0,0),.17*lift)
            turn(arm,"upper_arm.L",(1,0,0),-.46*lift)
            turn(arm,"forearm.L",(1,0,0),-.77*lift)
            turn(arm,"upper_arm.R",(1,0,0),-(.55+tighten*.12)*lift)
            turn(arm,"forearm.R",(1,0,0),-(1.01+tighten*.22)*lift)
            turn(arm,"hand.R",(0,0,1),tighten*.27*lift)
    timeline(arm,"Analyze" if arin else "Repair",2.2,work)
    def receive(v):
        for side in ("L","R"):
            turn(arm,f"upper_arm.{side}",(1,0,0),-.34*v)
            turn(arm,f"forearm.{side}",(1,0,0),-.90*v)
        turn(arm,"head",(1,0,0),-.22*v)
    keyed(arm,"ReceiveRecord",((1,0),(14,1),(30,1),(43,0)),receive)
    if arin:
        # Pose may be paired with the separate pad using the existing hand.R joint.
        keyed(arm,"PresentPad",((1,0),(14,1),(27,1),(40,0)),receive)
    return arm,mesh,reused,"SK_NPC_Common"


def heavy(name,k):
    source="SM_MOB_ELY_006_SiegeCrawler"
    arm,meshes=import_glb(RIGGED/"Mobs"/f"{source}.glb")
    for mesh in meshes:
        bpy.data.objects.remove(mesh,do_unlink=True)
    arm.name=name+" Siege Rig"
    reused=tracks(arm,{"Idle","Walk","Run","Turn_L_90","Turn_R_90"})
    assert {"Idle","Walk","Run"}<=reused
    extra=boss(k,arm.data.bones,74)
    dead=(0,-1.219,.951)
    extra.append(("dead",dead,(0,-1.219,1.05),"chest"))
    k.box(dead,(.339,.037,.240),"black","dead")
    append_bones(arm,extra)
    mesh=k.object(name,arm)
    arm.scale=(1.5,)*3
    def ready(v):
        move(arm,"charge",(0,-.071*v,0))
        turn(arm,"chest",(1,0,0),-.09*v)
        for side in (-1,1):
            turn(arm,f"halo.{side}",(0,1,0),side*.18*v)
    def barrage(v):
        ready(abs(v))
        move(arm,"port",(0,.07*max(0,-v),0))
        turn(arm,"port",(1,0,0),-.17*abs(v))
    def slam(v):
        ready(max(v,0))
        move(arm,"chest",(0,0,-.13*abs(v)))
        for side in ("L","R"):
            turn(arm,f"fore_upper.{side}",(1,0,0),.23*abs(v))
    def collapse(v):
        move(arm,"chest",(0,0,-.25*v))
        turn(arm,"chest",(1,0,0),.19*v)
        move(arm,"dead",(0,-.115*v,0))
        for side in (-1,1):
            turn(arm,f"halo.{side}",(0,1,0),side*.62*v)
            move(arm,f"halo.{side}",(side*.10*v,0,-.04*v))
    keyed(arm,"ChargeWindup",((1,0),(12,.5),(32,1)),ready)
    # Preserve the matched SiegeCrawler foot cycle while adding the Guardian's charge posture.
    run=next(t.strips[0].action for t in arm.animation_data.nla_tracks if t.name=="Run")
    arm.animation_data.action=run
    travel=[]
    scene=bpy.context.scene
    for i in range(24):
        frame=run.frame_range[0]+(run.frame_range[1]-run.frame_range[0])*i/23
        scene.frame_set(int(frame),subframe=frame%1)
        travel.append({b.name:b.matrix_basis.copy() for b in arm.pose.bones
                       if b.name.startswith(("fore_","hind_"))})
    arm.animation_data.action=None
    scene.frame_set(1)
    def charge(index):
        for bone,transform in travel[index].items():
            arm.pose.bones[bone].matrix_basis=transform
        ready(1.18*(1-index/23))
    keyed(arm,"Charge",((i+1,i) for i in range(len(travel))),charge)
    keyed(arm,"BarrageWindup",((1,0),(25,1)),barrage)
    keyed(arm,"Barrage",((1,1),(4,-1),(8,.84),(12,-.8),(17,.68),(22,-.6),(35,0)),barrage)
    keyed(arm,"ShockwaveWindup",((1,0),(14,.45),(35,1)),slam)
    keyed(arm,"Shockwave",((1,.35),(7,1.1),(15,.58),(36,0)),slam)
    keyed(arm,"Hit",((1,0),(4,1),(13,0)),
          lambda v:move(arm,"chest",(0,.045*v,-.025*v)))
    keyed(arm,"Death",((1,0),(8,.22),(30,.92),(45,1)),collapse)
    return arm,mesh,reused,source


def new_model(name,k):
    kind=name.rsplit("_",1)[-1]
    body=[("body",(0,0,.34),(0,0,.60),"root")]
    if kind=="Pico":
        arm=new_arm(name,body+pico(k))
        cast_animations(arm,kind,[])
    elif kind=="WardenTerminal":
        arm=new_arm(name,terminal(k))
        def open_gate(v):
            move(arm,"lens",(0,-.081*v,0))
            for side in (-1,1):
                move(arm,f"shutter.{side}",(side*.226*v,0,0))
            for i in range(3):
                a=math.radians(i*120+88)
                move(arm,f"ring.{i}",(.092*math.cos(a)*v,0,.092*math.sin(a)*v))
        keyed(arm,"Locked",((1,0),(30,0)),open_gate)
        keyed(arm,"Unlock",((1,0),(9,.12),(32,1)),open_gate)
        keyed(arm,"Unlocked",((1,1),(30,1)),open_gate)
    elif name.startswith("EN_"):
        builder={"ShardCrawler":shard,"EchoGunner":gunner,"BreachRam":ram,"SealEmitter":emitter}[kind]
        extra,legs=builder(k)
        light=next(r for r in extra if r[0]=="charge")
        # Offset the neutral cover behind the normal sensor so it can mask both warning colors.
        center=Vector(light[1])
        size={"ShardCrawler":(.301,.037,.062),"EchoGunner":(.098,.034,.271),
              "BreachRam":(.282,.048,.093),"SealEmitter":(.187,.037,.087)}[kind]
        center.y+=.025
        k.box(center,size,"black","dead")
        extra.append(("dead",center,center+Vector((0,0,.102)),"body"))
        arm=new_arm(name,body+extra)
        cast_animations(arm,kind,legs)
    else:
        props(k,kind)
        arm=None
    return arm,k.object(name,arm),set(),None


def split_rigid_source(obj, arm):
    """Store individually selectable armor, joint, and cargo pieces in the Blender source."""
    mesh=obj.data
    pieces=defaultdict(list)
    for poly in mesh.polygons:
        weights=mesh.vertices[poly.vertices[0]].groups
        pieces[obj.vertex_groups[weights[0].group].name].append(poly)
    for name,polygons in pieces.items():
        ids={}
        coords=[]
        faces=[]
        for poly in polygons:
            face=[]
            for old in poly.vertices:
                if old not in ids:
                    ids[old]=len(coords)
                    coords.append(mesh.vertices[old].co)
                face.append(ids[old])
            faces.append(face)
        data=bpy.data.meshes.new(name)
        data.from_pydata(coords,[],faces)
        for mat in mesh.materials:
            data.materials.append(mat)
        uv=data.uv_layers.new(name="Surface UV")
        for old,new in zip(polygons,data.polygons):
            new.material_index=old.material_index
            new.use_smooth=old.use_smooth
            for a,b in zip(old.loop_indices,new.loop_indices):
                uv.data[b].uv=mesh.uv_layers.active.data[a].uv
        part=bpy.data.objects.new(name,data)
        bpy.context.collection.objects.link(part)
        part.parent=arm
        group=part.vertex_groups.new(name=name)
        group.add(list(range(len(coords))),1,"REPLACE")
        part.modifiers.new("Deform","ARMATURE").object=arm
    bpy.data.objects.remove(obj,do_unlink=True)


def export(name):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps=FPS
    mats=palette(2048 if name.startswith("BOSS") else 1024)
    if name in ("CH_NEM_Arin","CH_NEM_Rook"):
        arm,obj,reused,reuse_source=humanoid(name,mats)
    elif name.startswith("BOSS"):
        arm,obj,reused,reuse_source=heavy(name,Kit(mats))
    else:
        arm,obj,reused,reuse_source=new_model(name,Kit(mats))
    obj.data.calc_loop_triangles()
    bpy.context.view_layer.update()
    triangles=len(obj.data.loop_triangles)
    points=[obj.matrix_world@v.co for v in obj.data.vertices]
    bounds=[[round(f(v[i] for v in points),5) for i in range(3)] for f in (min,max)]
    if arm:
        for track in arm.animation_data.nla_tracks:
            track.mute=False
        arm.data.pose_position="POSE"
    select([obj,arm] if arm else [obj],arm if arm else obj)
    path=GLBS/(name+".glb")
    bpy.ops.export_scene.gltf(filepath=str(path),export_format="GLB",use_selection=True,
                              export_animations=arm is not None,export_animation_mode="NLA_TRACKS",
                              export_frame_range=False,export_cameras=False,export_lights=False)
    clips=[]
    if arm:
        arm.data.pose_position="POSE"
        for track in arm.animation_data.nla_tracks:
            track.mute=True
            frames=track.strips[0].action.frame_range
            clips.append({"clip_id":track.name,"loop":track.name in {"Idle","Walk","Run","Charge","Locked","Unlocked","Standby","Warning","Analyze","Repair"} and
                          (track.name!="Charge" or name=="EN_NEM_BreachRam"),
                          "duration_seconds":round((frames[1]-frames[0])/FPS,4),
                          "reused":track.name in reused})
        for track in arm.animation_data.nla_tracks:
            if track.name in ("Idle","Locked"):
                arm.animation_data.action=track.strips[0].action
                frames=track.strips[0].action.frame_range
                bpy.context.scene.frame_end=round(frames[1])
                break
        bpy.context.scene.frame_set(1)
        arm.show_in_front=True
    # Front three-quarter view on open, with materials and no staging objects in the source.
    view=Vector((4,-7,3)).to_track_quat("Z","Y")
    if bpy.context.screen:
        for area in bpy.context.screen.areas:
            if area.type=="VIEW_3D":
                space=area.spaces.active
                space.region_3d.view_rotation=view
                space.region_3d.view_location=(0,0,(bounds[1][2]+bounds[0][2])/2)
                space.region_3d.view_distance=max(1,bounds[1][2]*2.7,-bounds[0][1]*4.7)
                space.region_3d.view_perspective="ORTHO"
                space.shading.color_type="MATERIAL"
    record={"asset_id":name,"mesh_name":obj.name,"category":"NEMEA","label_ko":ASSETS[name][0],
            "file":path.relative_to(ART).as_posix(),"vertices":len(obj.data.vertices),
            "triangles":triangles,"bounds_blender":bounds,"materials":[m.name for m in obj.data.materials]}
    if arm and name not in ("CH_NEM_Arin","CH_NEM_Rook"):
        split_rigid_source(obj,arm)
    bpy.context.preferences.filepaths.save_version=0
    bpy.ops.wm.save_as_mainfile(filepath=str(SOURCES/(name+".blend")))
    print("NEMEA",name,triangles,bounds,[c["clip_id"] for c in clips],flush=True)
    return {"asset":record,"blend":f"Source/Nemea/{name}.blend","motion_source":reuse_source,
            "clips":clips}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assets",nargs="*",metavar="ASSET")
    args=parser.parse_args(sys.argv[sys.argv.index("--")+1:] if "--" in sys.argv else [])
    if invalid:=set(args.assets)-ASSETS.keys():
        parser.error(f"unknown assets: {', '.join(sorted(invalid))}")
    for directory in (GLBS,SOURCES,PREVIEWS,WORK):
        directory.mkdir(parents=True,exist_ok=True)
    results={name:export(name) for name in (args.assets or ASSETS)}
    manifest=ART/"Data/nemea_assets.json"
    existing={} if not manifest.exists() else {row["asset"]["asset_id"]:row
                for row in json.loads(manifest.read_text(encoding="utf-8"))["models"]}
    existing.update(results)
    manifest.write_text(json.dumps({"schema_version":"1.0.0","models":list(existing.values())},
                                   ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    catalog_path=ART/"Data/asset_catalog.json"
    catalog=json.loads(catalog_path.read_text(encoding="utf-8"))
    catalog["assets"]=[r for r in catalog["assets"] if r["asset_id"] not in existing]
    catalog["assets"].extend(r["asset"] for r in existing.values())
    catalog_path.write_text(json.dumps(catalog,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")


if __name__=="__main__":
    main()
