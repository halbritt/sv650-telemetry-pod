# SV650 telemetry pod

This repository holds the routed six-layer, 90 × 110 mm telemetry PCB for the 2007 Suzuki SV650. Open [the KiCad project](project/telemetry-pod.kicad_pro) in KiCad 10 with its standard 3D model libraries installed.

[Top render](mechanical/renders/telemetry-pod-top.png) · [Bottom render](mechanical/renders/telemetry-pod-bottom.png) · [Populated enclosure and assembly instructions](mechanical/enclosure/BUILD.md) · [Current prototype review](https://artifact.harm.org/wf2v13/index.html) · [Design and firmware background](https://artifact.harm.org/j8d0ph/sv650-telemetry-design.html)

The [ESP32-S3 firmware and calibration guide](firmware/README.md) includes the recorder source, factory flash images, GNSS and wheel log readers, and checks against the KiCad connector map.

The [prototype order files](manufacturing/telemetry-pod-order-files.zip) contain the CAM archive, assembly BOM and placement list. The two-board assembly BOM uses alternate parts at D3 and R27. The AMPSEAL and SMA connectors are hand-fitted. See the [assembly notes](manufacturing/assembly/two-prototype-build/README.md) and the [fabrication notes](manufacturing/FABRICATION-NOTES.txt).

KiCad reported zero open connections and zero design-rule violations on the saved board. Supplier placement review and physical prototype testing are pending.

The [auxiliary power revision](POWER-REVISION.md) describes the dedicated 300 mA tracker, updated voltage-drop estimates and fault test. It supersedes the shared sensor/AUX supply shown in the earlier design report.
