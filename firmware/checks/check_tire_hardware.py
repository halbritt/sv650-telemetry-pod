"""Verify the CAN2 controller, silent gate, supply and both harness legs on the delivered CAD."""
import argparse
import json
from pathlib import Path
import xml.etree.ElementTree as E
import pcbnew as k

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('package',type=Path)
d=parser.parse_args().package
board=k.LoadBoard(str(d/'project/telemetry-pod.kicad_pcb'))
nets={n.get('name'):{(v.get('ref'),v.get('pin')) for v in n.findall('node')}
      for n in E.parse(d/'manufacturing/native-netlist.xml').findall('.//net')}
expected={'TIRE_CAN_H':['J1.29','J1.33','U21.7','R70.1'],'TIRE_CAN_L':['J1.30','J1.34','U21.6','JP1.2'],
          'TIRE_CAN_TERM':['R70.2','JP1.1'],'POD_TIRE_SUPPLY':['U25.10','J1.31'],'GND':['U25.6','J1.32'],
          'PRE_6V3':['U25.1','R81.1'],'SENSOR_POWER_TIRE_UVLO':['R81.2','R82.1','U25.2'],
          'SENSOR_POWER_TIRE_OVP':['R82.2','R83.1','U25.3'],'SENSOR_POWER_TIRE_RTN':['R83.2','U25.5'],
          'TIRE_CAN_TX':['U20.1','U21.1'],'TIRE_CAN_RX':['U20.2','U21.4'],'TIRE_CAN_OSC1':['U20.6','Y1.1'],
          'TIRE_CAN_OSC2':['U20.5','Y1.3'],'MCU_EN':['U1.3','U22.1'],'TIRE_CAN_TX_ENABLE':['U20.9','U22.2'],
          'TIRE_CAN_SILENT':['U21.8','U22.4'],'TIRE_CAN_CS':['U20.13','U1.8'],'TIRE_CAN_INT_N':['U20.4','U1.9'],
          'SPI_SCK':['U20.10','U1.20'],'SPI_MOSI':['U20.11','U1.19'],'SPI_MISO':['U20.12','U1.21']}
for name,pins in expected.items():
    for pin in pins:
        ref,num=pin.split('.')
        assert (ref,num) in nets['/'+name],(name,pin)
        pad=board.FindFootprintByReference(ref).FindPadByNumber(num)
        assert pad.GetNetname()=='/'+name,(name,pin)
for ref,val in [('U20','MCP2518FDT-E/SL'),('U21','TJA1051T/3/1J'),('U25','TPS26625DRCR'),('Y1','X1E0003410031 20MHz 12pF')]:
    assert board.FindFootprintByReference(ref).GetValue()==val
print(json.dumps(expected,indent=2))
