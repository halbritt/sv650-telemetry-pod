"""SV650 removable PCB carrier, panel and nonmetallic sleeve. Dimensions in mm."""
from pathlib import Path
from math import pi, sin, cos, dist
import cadquery as cq
from cadquery import Vector as V
import json, shutil, sys
import numpy as np
from cable import solve
out=Path(sys.argv[1]); out.mkdir(exist_ok=True,parents=True)
mech=out.parent
def box(x0,x1,y0,y1,z0,z1):
    return cq.Solid.makeBox(x1-x0,y1-y0,z1-z0,V(x0,y0,z0))
def cyl(r,h,p,d=(0,0,1)):
    return cq.Solid.makeCylinder(r,h,V(*p),V(*d))
def section(w,h,r,y0,y1):
    # Extrude a rounded X/Z rectangle along the longitudinal axis, centered on x52 z11.
    obj=cq.Workplane('XY').box(w,h,y1-y0).edges('|Z').fillet(r).val()
    return obj.rotate((0,0,0),(1,0,0),90).translate((52,(y0+y1)/2,11))
def unite(a,*ss):
    return a.fuse(*ss).clean()
def volume(s):return sum(p.Volume() for p in s.Solids())
def bbox(s):
    b=s.BoundingBox();return [round(q,4) for q in (b.xmin,b.xmax,b.ymin,b.ymax,b.zmin,b.zmax)]
def save(s,name):
    assert s.isValid() and len(s.Solids())==1,(name,s.isValid(),len(s.Solids()))
    cq.exporters.export(s,str(out/(name+'.step')))
def prof(rad,dx,dy,depth,z):
    # cap-to-case joint in the front flange
    return section(dx,dy,rad,z,z+depth)
face=-113.05
# The original TE coupon supplies the four screw holes, sealing aperture and latch bevel.
coupon=cq.importers.importStep(str(mech/'panel-local.step')).val().rotate((0,0,0),(1,0,0),90).translate((45,face,5.9894))
blank=section(146,70,9,face-3,face)
panel=unite(blank.cut(box(0,90,face-4,face+1,-5.9606,36.0394)),coupon)
# Continuous 3 mm web at both connector interfaces and a 6 mm structural perimeter.
rim=section(146,70,9,face-6,face-3).cut(section(119,53,4,face-7,face-2))
panel=unite(panel,rim)
# Amphenol 95-902-570-XXX recommended D-hole: 6.60 diameter, 6.10 flat-to-far-side.
sx,sz=100,15
bore=cyl(3.3,9,(sx,face-7,sz),(0,1,0)).intersect(box(90,sx+2.8,face-8,face+3,6,24))
panel=panel.cut(bore)
# Shoulder spacers enter after the PCB seats. Their flanges sit flush in the underside.
mounts=[(4,-4),(86,-4),(86,-106),(4,-106)]
tray=box(-8.2,109.0,face-.02,4.2,-9,-6)
for x,y in mounts:
    pocket=cyl(3.60,1.35,(x,y,-9.05)).intersect(box(x-4,x+2.90,y-4,y+4,-10,-7))
    tray=tray.cut(cyl(2.30,4,(x,y,-9.4))).cut(pocket)
# A gusset alongside each edge ties the PCB tray directly to the front cover.
for x in (-6.0,104.0):
    rib=cq.Workplane('YZ',origin=(x,0,0)).polyline([(face-.02,-7),(face-.02,2),(face+14,-7)]).close().extrude(3).val()
    tray=unite(tray,rib)
# Removable crossbar for the coax. A spacer at either end sets it above the PCB.
bar_y=-70
for x in (-3.5,104):
    tray=unite(tray,cyl(2.8,17,(x,bar_y,-6)))
    tray=tray.cut(cyl(1.25,8.5,(x,bar_y,3)))
carrier=unite(panel,tray)
# Unbroken rear wall, side walls and roof. Separate front ring adds stock for external captive nuts.
sleeve=unite(section(128,52,6,face,28), section(146,70,9,face,face+11))
sleeve=sleeve.cut(section(122,46,3,face-1,25))
# Ring centers 128 x 52, R8. Groove width 2.8, depth 1.5.
groove=section(130.8,54.8,9.4,face-.01,face+1.5).cut(section(125.2,49.2,6.6,face-.02,face+1.51))
sleeve=sleeve.cut(groove)
screws=[(x,z) for z in (-19.5,41.5) for x in (-10,21,52,83,114)]+[(-16.5,11),(120.5,11)]
for x,z in screws:
    carrier=carrier.cut(cyl(1.7,8,(x,face-7,z),(0,1,0)))
    sleeve=sleeve.cut(cyl(1.7,11.2,(x,face-.1,z),(0,1,0)))
    # Nut pockets stay outside the seal. Their flats take closure torque.
    pocket=cq.Workplane('XY').polygon(6,5.70/cos(pi/6)).extrude(4.1).val()
    pocket=pocket.rotate((0,0,0),(1,0,0),90).translate((x,face+11.05,z))
    sleeve=sleeve.cut(pocket)
# Upper and lower guide rails straddle only the edges of the drawer.
for x1,x2 in ((-9.2,-6.7),(107.5,113.2)):
    sleeve=unite(sleeve,box(x1,x2,-102,4,-10.8,-9.25),box(x1,x2,-102,4,-5.75,-4))
feet=[]
for xside in (-1,1):
    x=-18 if xside==-1 else 122
    for y in (-85,-10):
        x0,x1=(x-6,-8) if xside==-1 else (112,x+6)
        lug=box(x0,x1,y-7,y+7,-24,-14)
        # The inboard pedestal joins the dry exterior of the floor.
        lug=unite(lug,box(-11.5 if xside==-1 else 111, -8 if xside==-1 else 115.5,y-7,y+7,-16,-10))
        lug=lug.cut(cyl(2.75,12,(x,y,-25)))
        sleeve=unite(sleeve,lug);feet.append((x,y))
# Centerline starts at J2, passes through two smooth R18 arcs, and ends at the external SMA datum.
def path(length):
    a,b,mid,lead,rear=solve(length)
    p=np.array([83.,-28.])
    pts=[p.copy()];edges=[]
    def vec(p):return V(float(p[0]),float(p[1]),sz)
    def line(q):
        nonlocal p
        edges.append(cq.Edge.makeLine(vec(p),vec(q)));pts.append(q.copy());p=q
    def arc(angle,delta,sign):
        nonlocal p
        c=p+sign*18*np.array([-sin(angle),cos(angle)])
        def end(t):return c-sign*18*np.array([-sin(t),cos(t)])
        q=end(angle+delta)
        edges.append(cq.Edge.makeThreePointArc(vec(p),vec(end(angle+delta/2)),vec(q)))
        pts.extend(end(t) for t in np.linspace(angle,angle+delta,60)[1:]);p=q
    line(p+lead*np.array([cos(a),sin(a)]));arc(a,b-a,1);line(p+mid*np.array([cos(b),sin(b)]))
    arc(b,1.5*pi-b,-1);line(p+np.array([0.,-rear]))
    wire=cq.Wire.assembleEdges(edges)
    assert abs(wire.Length()-length)<.002 and dist(p,(100,-125))<.001
    return wire,pts,a
wire,pts,angle=path(152.4)
px=[]
for length in (146.05,152.4,158.75):
    _,samples,_=path(length);v=[p[0]+(bar_y-p[1])*(q[0]-p[0])/(q[1]-p[1]) for p,q in zip(samples,samples[1:]) if min(p[1],q[1])<=bar_y<max(p[1],q[1])]
    assert len(v)==1;px.extend(v)
crossbar=box(-7.2,107,bar_y-3,bar_y+3,11,13.65)
for x in (-3.5,104):
    crossbar=crossbar.cut(cyl(1.65,4,(x,bar_y,10.9)))
# Slot array permits tie positions for the cable length tolerance.
for x in np.arange(min(px)-5,max(px)+6,4.0):
    crossbar=crossbar.cut(box(x-.8,x+.8,bar_y-1.8,bar_y+1.8,10,14))
circle=cq.Wire.makeCircle(1.25,V(83,-28,sz),V(cos(angle),sin(angle),0))
route=cq.Solid.sweep(circle,[],wire)
# Interior cable and connector clearance solids, kept separate from polymer and actual parts.
inside=route.intersect(box(-10,112,face,26,0,34))
boot=cyl(3,25.4,(83,-28,sz),(cos(angle),sin(angle),0))
jack=cyl(5.5,26,(100,face,sz),(0,1,0))
elbow=cyl(5.3,7.8,(83,-28,11.3))
envelope=unite(inside,boot,jack,elbow)
for s,n in [(sleeve,'sleeve'),(carrier,'front-carrier'),(crossbar,'coax-bridge'),(envelope,'coax-clearance')]:save(s,n)
# A turned spacer is installed from below. Its upper spigot locates the PCB.
flange=cyl(3.50,1.25,(0,0,-8.95)).intersect(box(-4,2.8,-4,4,-10,-7))
spacer=unite(flange,cyl(2.25,7.70,(0,0,-7.70)),cyl(1.525,1.30,(0,0,0)))
spacer=spacer.cut(cyl(1.025,6.5,(0,0,-5.15)))
save(spacer,'pcb-spacer-tap-M2_5')
def clearance(a,b):return round(a.distance(b),4)
for a,b in ((sleeve,carrier),(sleeve,crossbar),(carrier,crossbar),(sleeve,envelope),(carrier,envelope),(crossbar,envelope)):
    assert volume(a.intersect(b))<.002,(bbox(a),bbox(b),volume(a.intersect(b)))
data=dict(cadquery=cq.__version__,mounts=mounts,flange_screws=screws,feet=feet,body_bounds_mm=bbox(sleeve),cap_bounds_mm=bbox(carrier),cable_crossbar_x_mm=px,
    gland=dict(width_mm=2.8,depth_mm=1.5,corner_radius_mm=8,centerline_mm=2*(128+52)+(2*pi-8)*8,ring_id_mm=106,ring_cs_mm=2),
    assembled_parts_nominal_interference_mm3=0,coax_to_sleeve_mm=clearance(envelope,sleeve))
(out/'shell-geometry.json').write_text(json.dumps(data,indent=2))
print(data,flush=True)
