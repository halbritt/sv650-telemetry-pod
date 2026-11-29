"""Verify each switched wheel rail, divider and mux input, including the ADS1119 address straps."""
import json
import sys
from xml.etree import ElementTree as ET
tree=ET.parse(sys.argv[1])
nets={net.get('name'):{(p.get('ref'),p.get('pin')) for p in net.findall('node')}
      for net in tree.findall('./nets/net')}
values={c.get('ref'):c.findtext('value') for c in tree.findall('./components/comp')}
assert values['U29']=='ADS1119IPW'
assert {('U29','1'),('U29','4'),('U29','5')}<=nets['/GND'] and ('U29','2') in nets['/+3V3']
for pin,line,mcupin in [('15','SDA','22'),('16','SCL','23')]:
    assert {('U29',pin),('U1',mcupin)}<=nets['/DIAG_I2C_'+line]
for index,(side,jpin,top,adc,sw) in enumerate([('FRONT','23',148,'11','U23'),('REAR','26',152,'10','U24')]):
    pad=lambda offset,number:(f'R{top+offset}',str(number))
    name=f'/DIAG_U29_AIN{index}'
    assert {('J1',jpin),pad(0,1),(sw,'10')}<=nets[f'/POD_WHEEL_{side}_SUPPLY']
    assert nets[name+'_UPPER1']=={pad(0,2),pad(1,1)}
    assert nets[name+'_UPPER2']=={pad(1,2),pad(2,1)}
    assert {pad(2,2),pad(3,1),('U29',adc),(f'C{115+index}','1')}==nets[name]
    assert {pad(3,2),(f'C{115+index}','2')}<=nets['/GND']
    assert all(values[f'R{i}'].startswith('499 kohm ') for i in range(top,top+3))
    assert values[f'R{top+3}'].startswith('4.99 kohm ')
print(json.dumps(dict(adc='ADS1119IPW',address='0x44',channels=['front J1.23 AIN0','rear J1.26 AIN1'],
                      divider=301,nominal_millivolts_per_code=4.703125)))
