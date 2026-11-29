"""Check named connector contacts on the netlist and PCB, and describe the new auxiliary, wheel and storage paths."""
import argparse
import csv
import json
from pathlib import Path
import re
import xml.etree.ElementTree as E
import pcbnew as k

ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('package',type=Path);ap.add_argument('--write',action='store_true')
a=ap.parse_args();d=a.package
board=k.LoadBoard(str(d/'project/telemetry-pod.kicad_pcb'))
nets={n.get('name'):{(x.get('ref'),x.get('pin')):x.get('pinfunction','') for x in n.findall('node')}
      for n in E.parse(d/'manufacturing/native-netlist.xml').findall('.//net')}
def check(net,*nodes):
    for node in nodes:
        ref,num=node.split('.')
        assert (ref,num) in nets[net],(net,node)
        pad=board.FindFootprintByReference(ref).FindPadByNumber(num)
        assert pad and pad.GetNetname()==net,(net,node)
p=d/'io-map.csv'
with p.open(newline='') as f:rows=list(csv.DictReader(f))
index={r['Connector_Pin']:r for r in rows}
mapped={}
def describe(pin,direction,domain,destination,notes):
    row=index[pin]
    data=dict(Direction_Class=direction,Voltage_Current_Domain=domain,External_Destination=destination,Notes=notes)
    if a.write:row.update(data)
    else:assert all(row[k]==v for k,v in data.items()),pin
    mapped[pin]=destination
for i in range(4):
    pin=17+i;r=34+i*3;ch=4+i
    check('/POD_AUX%d_SIGNAL'%(i+1),f'J1.{pin}',f'JP{i+2}.2',f'R{r}.1')
    check(f'/THERM_AUX{i+1}_SELECT',f'JP{i+2}.1',f'R{170+i}.2')
    check(f'/AFE_DIV{ch}',f'R{r}.2',f'R{r+1}.1',f'U13.{[3,5,10,12][i]}')
    check(f'/AFE_BUF{ch}',f'R{r+2}.1',f'U13.{[1,7,8,14][i]}')
    check(f'/ADC_AIN{ch}',f'R{r+2}.2',f'U4.{ch+1}')
    describe(f'J1-{pin}','Analog_Input','0–5 V nominal',
        f'Auxiliary sensor {i+1} voltage output or passive thermistor signal',
        f'U4 MCP3208 channel {ch} through U13. JP{i+2} selects the optional 10 kΩ thermistor pull-up. External sensor assignment is user-configurable.')
for net,mp,ad in [('ADC_CS',17,10),('SPI_SCK',20,13),('SPI_MOSI',19,11),('SPI_MISO',21,12)]:
    check('/'+net,f'U1.{mp}',f'U4.{ad}')
check('/PRE_6V3', 'L1.2', 'C134.1', 'U33.8')
check('/SETPOINT_5V', 'U11.6', 'U33.5', 'U6.5')
check('/POD_5V_SENSOR', 'U6.1', 'U6.4')
check('/AUX_5V_PRE', 'U33.1', 'U33.4', 'C135.1', 'C124.1', 'U30.1', 'R162.1')
check('/POD_5V_AUX', 'U30.10', 'J1.21')
check('/+3V3', 'U10.1', 'U10.5')
check('/GNSS_LNA_EN', 'U3.14', 'U10.3')
check('/ANT_LIMITED', 'U10.6', 'R26.1')
check('/ANT_BIAS', 'R26.2', 'L3.1', 'C42.1')
check('/POD_GNSS_RF', 'L3.2', 'U3.11', 'J2.1')
describe('J2-1', 'RF_Input', '50 ohm GNSS RF with switched 3.3 V nominal DC bias',
         'External active GNSS antenna in cowl; upward facing; cable <=500 mm',
         'U3 enables U10. U10 feeds the SMA center through R26 (10 ohm) and L3. ILIM is tied to IN for a nominal 75 mA fault limit.')
describe('J1-21','Power_Output','Protected nominal 5 V','Common auxiliary sensor supply','U33 supplies U30 independently of primary tracker U6. J1-21 feeds the four auxiliary sensors through the external harness.')
describe('J1-22','Ground_Return','Sensor return','Common auxiliary sensor return','Use the pod sensor return for auxiliary voltage and thermistor connections.')
for i,side in enumerate(('front','rear')):
    rail=f'U{23+i}';dref=f'D{102+i}';mp=[39,38][i];r=112+9*i;pin=23+i*3
    check('/PRE_6V3',rail+'.1')
    check(f'/POD_WHEEL_{side.upper()}_SUPPLY',rail+'.10',f'J1.{pin}')
    check(f'/POD_WHEEL_{side.upper()}_SIGNAL',dref+'.3',f'J1.{pin+1}')
    check(f'/WHEEL_{side.upper()}_DIODE_OUT',dref+'.2',f'R{r}.1')
    check(f'/WHEEL_{side.upper()}_FILTERED',f'R{r}.2',f'U26.{[2,6][i]}')
    check(f'/WHEEL_{side.upper()}_OUT',f'U26.{[1,7][i]}',f'R{r+6}.1')
    check(f'/WHEEL_{side.upper()}_CAPTURE',f'R{r+6}.2',f'U1.{mp}')
    dest=f'{side.capitalize()} three-wire Hall wheel-speed sensor'
    describe(f'J1-{pin}','Power_Output','Protected nominal 6.3 V',dest+' supply',rail+' supplies this wheel independently.')
    describe(f'J1-{pin+1}','Digital_Input','Open-collector signal pulled to protected wheel supply',dest+' pulse output',
             f'U26 comparator conditions the pulse for U1 module pad {mp}, GPIO{i+1}. Sensor/ring mechanical fit requires measurement.')
    describe(f'J1-{pin+2}','Ground_Return','Sensor return',dest+' return','Returns the same sensor mounted at this wheel.')
for pos,signal in [(1,'DAT2'),(2,'DAT3'),(3,'CMD'),(5,'CLK'),(7,'DAT0'),(8,'DAT1'),(9,'CD')]:
    row=index[f'J3-{pos}'];mp=row['MCU_Pin'];net='/SD_'+signal
    check(net,f'J3.{pos}',f'U1.{mp}')
    gpio=re.match(r'IO(\d+)_',nets[net]['U1',mp])[1]
    direction='Digital_Input' if signal=='CD' else 'Digital_Output' if signal=='CLK' else 'Bidirectional_Digital'
    describe(f'J3-{pos}',direction,'3.3 V logic','microSD socket card-detect switch' if signal=='CD' else 'microSD card '+signal+' contact',f'Direct to ESP32-S3 module pad {mp}, GPIO{gpio}.')
for pos,dest in [(4,'microSD card VDD contact'),(6,'microSD card VSS contact'),(10,'microSD card-detect switch common'),('SH','microSD connector shield')]:
    describe(f'J3-{pos}','Power_Output' if pos==4 else 'Ground_Return','3.3 V' if pos==4 else 'Ground',dest,'Internal removable logging medium.')
describe('J1-35','No_Connect','N/A','Reserved cavity, intact 776164-1 wire-seal diaphragm',
         'Leave this position unpopulated. For a pierced unused standard-wire seal, fit TE 770678-1 per TE 114-16016 S3 section 3.5.C.')
describe('BLE-RADIO','Bidirectional_RF','BLE 5.0','RaceChrono Pro phone or Bluetooth field-update client',
         'Single ESP32-S3 radio connection. RaceChrono DIY service 0x1FF8 and authenticated firmware update service. Physical range requires the installed pod.')
physical={f'{ref}-{num}' for net in nets.values() for ref,num in net if ref in ('J1','J2','J3') or re.fullmatch(r'TP[1-6]',ref)}
assert physical==set(index)-{'BLE-RADIO'}
for pin in physical:
    ref,num=pin.split('-');r=index[pin]
    net=r['Net'] if pin!='J1-35' else 'unconnected-(J1-Pin_35-Pad35)'
    check(net,ref+'.'+num)
    assert r['External_Destination'] not in ('','unknown') and r['Direction_Class'] not in ('','unknown')
if a.write:
    with p.open('w',newline='') as f:
        w=csv.DictWriter(f,fieldnames=rows[0].keys());w.writeheader();w.writerows(rows)
print(json.dumps(dict(schematic_and_pcb_contacts=len(physical),wireless_rows=1,destinations_completed={k:v for k,v in mapped.items() if k not in ("BLE-RADIO","J1-35")},wireless_destination=mapped["BLE-RADIO"]),indent=2))
