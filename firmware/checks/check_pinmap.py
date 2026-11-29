"""Compare every firmware GPIO and its peripheral endpoint to the exported KiCad netlist."""
import argparse
import json
import re
from pathlib import Path
import xml.etree.ElementTree as ET

signals = {
    'SENSOR_FAULT': ('SENSOR_FAULT_N','U18.6'),
    'IMU_INT': ('IMU_INT1','U2.4'),
    'GNSS_TX': ('GNSS_RX_IN','U3.21'), 'GNSS_RX': ('GNSS_TX_OUT','U3.20'),
    'GNSS_PPS': ('GNSS_PPS','U3.3'),
    'SD_D0': ('SD_DAT0', 'J3.7'), 'SD_D1': ('SD_DAT1', 'J3.8'),
    'SD_D2': ('SD_DAT2', 'J3.1'), 'SD_D3': ('SD_DAT3', 'J3.2'),
    'SD_CD': ('SD_CD', 'J3.9'), 'SD_CLK': ('SD_CLK', 'J3.5'), 'SD_CMD': ('SD_CMD','J3.3'),
    'POWER_FAIL': ('POWER_FAIL_N','U19.6'), 'CAN_TX': ('TWAI_TX','U100.1'),
    'CAN_RX': ('TWAI_RX','U100.4'), 'SPI_CLK': ('SPI_SCK','U4.13'),
    'SPI_MISO': ('SPI_MISO','U4.12'), 'SPI_MOSI': ('SPI_MOSI','U4.11'),
    'ADC_CS': ('ADC_CS','U4.10'), 'IMU_CS': ('IMU_CS','U2.12'),
    'TIRE_INT': ('TIRE_CAN_INT_N','U20.4'), 'TIRE_CS': ('TIRE_CAN_CS','U20.13'), 'DIAG_SDA': ('DIAG_I2C_SDA','U29.15'), 'DIAG_SCL': ('DIAG_I2C_SCL','U29.16'), 'WHEEL_FRONT': ('WHEEL_FRONT_CAPTURE','R118.2'),
    'WHEEL_REAR': ('WHEEL_REAR_CAPTURE','R127.2')
}

def check(netlist):
    src = (Path(__file__).resolve().parents[1]/'main/board.h').read_text()
    pins = dict(re.findall(r'PIN_(\w+)\s*=\s*(\d+)', src))
    assert pins.keys() == signals.keys()
    nets = {n.attrib['name']:n for n in ET.parse(netlist).findall('.//net')}
    for key,(net, endpoint) in signals.items():
        nodes = nets['/'+net].findall('node')
        gpio = [n.get('pinfunction','').split('_')[0] for n in nodes if n.get('ref')=='U1']
        assert gpio == ['IO'+pins[key]], (key, gpio)
        assert endpoint in {f'{n.get("ref")}.{n.get("pin")}' for n in nodes}, (key,endpoint)
    print(json.dumps({'compared_gpios':len(pins),'peripheral_endpoints':len(signals)}))
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('netlist')
    check(parser.parse_args().netlist)
