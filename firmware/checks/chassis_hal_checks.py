"""Drive the real IMU acquisition and CAN transmit tasks with a virtual-time SPI/TWAI/RTOS."""
import argparse
import shutil
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory
root=Path(__file__).resolve().parents[1]
a=argparse.ArgumentParser(description=__doc__);a.add_argument('--log',type=Path);args=a.parse_args()
with TemporaryDirectory() as td:
    t=Path(td);fixture=root/'checks/chassis_fixture'
    for hdr in ['esp_err.h','esp_log.h','esp_twai.h','esp_timer.h','esp_check.h','driver/gpio.h','driver/spi_master.h',
                'freertos/FreeRTOS.h','freertos/task.h','freertos/queue.h']:
        p=t/hdr;p.parent.mkdir(parents=True,exist_ok=True);p.write_text('#include "sdk.h"\n')
    subprocess.run(['cc','-O2','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',
                    '-DPOD_SUSP_PATH="SUSP.CAL"','-I'+str(fixture),'-I'+str(t),'-I'+str(root/'main'),
                    *[str(root/'main'/f) for f in ('imu.c','motion.c','chassis.c','pod_can.c','log_writer.c','log_format.c')],
                    str(fixture/'sim.c'),'-lm','-o',str(t/'sim')],check=True)
    subprocess.run([t/'sim',t/'fixture.bin'],cwd=t,check=True)
    if args.log:shutil.copyfile(t/'fixture.bin',args.log)
