from pathlib import Path
from itertools import product
from math import sqrt,pi
import json,sys
d=Path(sys.argv[1]);rows=[]
for w,h,r,diam,cs,depth,width,gap in product((127.9,128.1),(51.9,52.1),(7.9,8.1),(105.1,106.9),(1.91,2.09),(1.47,1.53),(2.74,2.86),(0,.06)):
 length=2*(w+h)+(2*pi-8)*r;stretch=length/(pi*(diam+cs));after=cs/sqrt(stretch)
 area=width*(depth+gap)-2*(1-pi/4)*.12**2
 rows.append([stretch-1,1-(depth+gap)/after,(pi*after**2/4)/area])
bounds=[[round(100*min(a),2),round(100*max(a),2)] for a in zip(*rows)]
assert 0<bounds[0][0]<bounds[0][1]<5 and 14<bounds[1][0] and bounds[1][1]<32 and bounds[2][1]<86
# Ideal gas differential at constant volume, sealed at 20 C, before polymer or seal deflection.
area_mm=128*52-(4-pi)*8**2;pressure=[101.325*(T/293.15-1) for T in (253.15,358.15)]
out=dict(ring='ORS-metric-106x2-NBR70',cases=len(rows),dimensions_mm=dict(groove_width_tolerance=.06,groove_depth_tolerance=.03,centerline_tolerance=.10,root_radius_max=.12,post_assembly_flange_gap_max=.06,ring_id_tolerance=.90,ring_cs_tolerance=.09),
   stretch_percent=bounds[0],compression_percent=bounds[1],groove_fill_percent=bounds[2],ambient_pressure_kPa=101.325,temperature_only_pressure_kPa=pressure,projected_area_mm2=area_mm,temperature_only_flange_force_N=[v*area_mm/1000 for v in pressure],
   limitation='Estimated gland geometry at room temperature. The clamped flange gap, compound expansion, compression set and shell compliance need measurement.')
(d/'seal-tolerances.json').write_text(json.dumps(out,indent=2));print(out)
