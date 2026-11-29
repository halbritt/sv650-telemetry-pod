"""Cross-check the IMU's top-view axes, silk arrows and chassis analog paths on the delivered CAD."""
import argparse
import json
import xml.etree.ElementTree as E
from pathlib import Path
import pcbnew as k
a=argparse.ArgumentParser(description=__doc__);a.add_argument('package',type=Path);base=a.parse_args().package
b=k.LoadBoard(str(base/'project/telemetry-pod.kicad_pcb'))
u=b.FindFootprintByReference('U2')
assert u.GetLayer()==k.F_Cu and u.GetOrientationDegrees()==0
def pad(n):
    p=u.FindPadByNumber(str(n)).GetPosition()
    return (p.x,p.y)
def direction(a,b):
    x,y=b[0]-a[0],b[1]-a[1]
    return ((x>0)-(x<0),(y>0)-(y<0))
def point(p):return (round(k.ToMM(p.x),3),round(k.ToMM(p.y),3))
axes=[direction(pad(1),pad(11)),direction(pad(4),pad(1))]
draw=b.GetDrawings()
segs={(point(s.GetStart()),point(s.GetEnd())) for s in draw if isinstance(s,k.PCB_SHAPE) and s.GetLayer()==k.F_SilkS}
texts={t.GetText() for t in b.GetDrawings() if isinstance(t,k.PCB_TEXT) and t.GetLayer()==k.F_SilkS}
assert {'X FWD','Y LEFT','Z UP'}<=texts
for i,end in enumerate([(27,12),(21,6)]):
    assert ((21,12),end) in segs and direction((21,12),end)==axes[i]
    assert len({p for a,p in segs if a==end})>=2
nets={n.get('name'):{(x.get('ref'),x.get('pin')) for x in n.findall('node')} for n in E.parse(base/'manufacturing/native-netlist.xml').findall('.//net')}
def check(name,*pins):assert {(a,str(b)) for a,b in pins}<=nets['/'+name],(name,pins)
check('POD_FRONT_FORK_SIGNAL',('J1',6),('R201',1));check('POD_REAR_SHOCK_SIGNAL',('J1',9),('R202',1))
for i,kind in enumerate(['FRONT','REAR']):
    check(kind+'_TRAVEL_SENSE',('R'+str(201+i),2),('U32',[3,5][i]))
    check(kind+'_TRAVEL_BUFFERED',('U32',[1,7][i]),('U32',[2,6][i]),('R'+str(10+3*i),1))
    check('POD_'+kind+'_BRAKE_SIGNAL',('J1',12+3*i),('R'+str(16+3*i),1))
for i in range(4):
    r=10+3*i
    check('AFE_DIV'+str(i),('R'+str(r),2),('R'+str(r+1),1),('U8',[3,5,10,12][i]))
    check('GND',('R'+str(r+1),2))
    check('AFE_BUF'+str(i),('U8',[1,7,8,14][i]),('U8',[2,6,9,13][i]),('R'+str(r+2),1))
    check('ADC_AIN'+str(i),('R'+str(r+2),2),('U4',i+1))
print(json.dumps(dict(imu_face='top',angle_deg=u.GetOrientationDegrees(),top_view_native_axes=axes,
                      silk_agrees=True,connector_to_adc={'J1.6':'CH0','J1.9':'CH1','J1.12':'CH2','J1.15':'CH3'})))
