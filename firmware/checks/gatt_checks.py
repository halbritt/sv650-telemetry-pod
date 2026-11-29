"""Run the production GATT table, callbacks and scheduler with host stack/clock fixtures."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
fw=Path(__file__).resolve().parents[1]
fixture=fw/'checks/ble_fixture'
with TemporaryDirectory() as temp:
    root=Path(temp)
    for name in ('esp_err.h','esp_log.h','esp_timer.h','nvs_flash.h','freertos/FreeRTOS.h','freertos/queue.h',
                 'nimble/nimble_port.h','nimble/nimble_port_freertos.h','host/ble_hs.h','host/ble_uuid.h',
                 'services/gap/ble_svc_gap.h','services/gatt/ble_svc_gatt.h'):
        p=root/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text('#include "sdk.h"\n')
    exe=root/'gatt'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',
                    '-I'+str(root),'-I'+str(fixture),'-I'+str(fw/'main'),str(fw/'main/rc_ble.c'),
                    str(fw/'main/racechrono.c'),str(fixture/'sim.c'),'-o',str(exe)],check=True)
    subprocess.run([exe],check=True)
