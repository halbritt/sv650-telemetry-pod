# SV650 telemetry recorder

This ESP32-S3 image records GNSS position, motion and UTC as well as eight MCP3208 input codes per scan (200 scans/s scheduled), received and locally generated 500 kbit/s classic CAN1 telemetry, and 100 Hz pulse-count and timing snapshots from each wheel conditioner. Record timestamps are ESP32 microseconds since boot; GNSS records also preserve the receiver epoch. Analog invalid-channel bits, skipped scan periods and queue-overflow counts are distinct. Wheel records identify front (0) or rear (1). The wheel decoder uses a separate measured pulse count per revolution and loaded rolling circumference for each wheel. CAN frames retain ID, flags, DLC and payload. The IMU, chassis calibration and CAN mappings appear below.

## First build and board checks

The production images target the 8 MiB ESP32-S3. For initial wired programming, use the four offsets in [flash_args](image/build/flash_args) with the corresponding files in that directory. For a source build, use the ESP-IDF version in [Build and checks](#build-and-checks). Use the installed KiCad 10 CLI to export the pin map from the current schematic before running the hardware checks. Run these commands from the firmware directory.

    kicad-cli sch export netlist --format kicadxml -o ../manufacturing/native-netlist.xml ../project/telemetry-pod.kicad_sch
    python3 checks/check_pinmap.py ../manufacturing/native-netlist.xml
    /usr/bin/python3 checks/check_connector_map.py ..
    /usr/bin/python3 checks/check_motion_hardware.py ..
    /usr/bin/python3 checks/check_tire_hardware.py ..
    python3 checks/check_wheel_hardware.py ../manufacturing/native-netlist.xml

The three CAD checks use the Python interpreter with KiCad’s pcbnew bindings.

## Wheel speeds and calibration

J1 pins 23/24/25 carry front Hall sensor supply/signal/return and 26/27/28 carry rear supply/signal/return. The 6.3 V branches are switched separately. Use a three-wire open-collector Hall pickup. The board inverts the pickup signal before the rising-edge interrupt. One suitable target passage should generate one captured pulse. The initial sensor candidate is a ZF GS100502. Wheel/carrier identity, tooth profile, thickness, bracket stiffness, runout, air gap and installed cable loss still need measurement on the GSXR wheels. The nominal supply, output and target requirements appear in [ZF's datasheet](https://switches-sensors.zf.com/wp-content/uploads/2024/09/Datasheet_GS1005-GS1007_EN_2024-09-11.pdf).

1. Count the actual pulses per full wheel revolution for each installed target. Rotate through several complete turns and use the difference between the cumulative counts. Check that the count per revolution is repeatable at several starting positions.
2. At operating tire pressure and with representative load, mark the tire and ground and roll several full turns in a straight line. Divide distance traveled in mm by revolutions. Record separate front and rear values. Rolling circumference changes with pressure, load and tire wear.
3. Export a closed segment using the four measured values. This example uses the **synthetic file's** 30 pulses/rev and 2000 mm front, 24 pulses/rev and 1900 mm rear.

    python3 tools/read_wheels.py example/wheel-example.bin --front-ppr 30 --front-rollout-mm 2000 --rear-ppr 24 --rear-rollout-mm 1900 > wheels.csv

The file contains microsecond timestamps, cumulative counts modulo 2³², the latest edge interval and age, measured board supply, pulse frequency, wheel rpm, speed in km/h and status. Computed speed is the wheel's circumferential speed. A slipping tire can disagree with GNSS ground speed. The recorder needs no installation constants. The supplied decoder computes frequency from captured intervals, averaging over the last two adjacent valid snapshots at higher pulse rates. Historical logs with individual kind-6 edges remain readable. Their counts start at the first edge in the segment and their supply is unmeasured. A recorder loss marker breaks the legacy timing history.

The present image logs a kind-18 snapshot per wheel at 100 Hz. Its 16-byte little-endian payload is pulse count (uint32), last interval in µs (uint32), age since last edge in µs (uint32), signed ADS1119 code (int16) and supply sample age in ms (uint16). All-ones age is unavailable or saturated. A zero interval is unavailable. Flags 0, 1 and 2 respectively mark a fresh supply reading, a supply inside the operating window and usable pulse timing. The raw count continues through a fault. The release reads U29 at I²C address 0x44 with SDA on GPIO14 and SCL on GPIO21, gain 4, internal 2.048 V reference and a 301:1 divider. Each count corresponds to 4.703125 mV at the board connector. Compare the logged voltages with a meter both at the board and at the loaded pickup. The decoder shows voltage at the board.

Two edges after rail recovery are required before speed is available. A bus error, a conversion taking over 20 ms to read, a reading older than 100 ms, or board voltage outside the nominal 5.4–7.2 V diagnostic window invalidates speed. A pulse interval expires after twice its duration or two seconds, whichever comes first. At very low speeds and after stopping the file can contain blank speed. A stationary wheel, an open signal wire and a signal short held at a constant level can all give silence. Counts mark all captured edges, including electrical noise. Hardware measurements must establish clean pulses, attainable rate, supply error, and acceptable operation with installed targets.

The software checks run from this directory.

    python3 checks/wheel_checks.py /path/to/scratch
    python3 checks/wheel_decoder_cases.py
    python3 checks/check_wheel_hardware.py ../manufacturing/native-netlist.xml

## Chassis telemetry

U2 is an LSM6DSO32TR on four-wire SPI, chip select GPIO10 and data-ready GPIO6. Native +X follows the X FWD arrow, +Y follows Y LEFT, and +Z points out of the component side. Install the assembly to match the motorcycle axes. The data-ready task reads a 12-byte gyro/accelerometer burst at nominal 833 Hz, with block-update protection and a 1 MHz SPI clock. Both output data-ready bits must be set. It checks the chip ID and register readback, records missed arrivals and reinitializes on a stalled or failed device. Accelerometer range is ±32 g and gyro range is ±2000°/s. The sensor LPFs select 833/20 Hz for acceleration and 49.4 Hz for gyro; two software poles at nominal 28 Hz precede the 100 Hz output.

Allow a stationary alignment after powering up. The estimator averages gravity and gyro bias over a quiet second, with wheel, rate, acceleration magnitude and available speed checks. During motion, fresh GNSS speed and its filtered derivative estimate forward acceleration and the contribution of body rotation at speed. The filtered gyro propagates the direction of local vertical between corrections. The reported angles use right lean positive and nose-up pitch positive. If aiding expires for over three seconds, the angles become unavailable. When corrections resume, agreement within about 2° for 0.4 s is required. Gyro clipping and long sample gaps require stationary realignment. Sideslip, rapid grade changes, bad wheel sensors, vibration and GNSS speed error require testing on the bike. A disconnected wheel sensor can look stationary.

    python3 tools/read_motion.py example/synthetic-chassis.bin > motion.csv

The IMU record (kind 12) contains six signed little-endian counts in body gyro XYZ and accelerometer XYZ order, followed by signed right-lean and nose-up-pitch centidegrees. Gyros have the stationary bias removed once aligned. An unavailable angle is -32768. Flag bits 0–5 mean aligned, aided on the sample, angles available, sensor clipped during the interval, time discontinuity and the ECU wire format's range exceeded. CSV reports unavailable angles as blank. Kind 13 reports initialization failure (1), missed samples (2) or a stream reset (3).

| CAN1 ID | Nominal rate | Payload and eligibility |
|---|---:|---|
| 0x174 / 0x178 / 0x17C | 100 Hz each | Yaw/lateral, roll/longitudinal, pitch/vertical pairs. Unsigned little-endian words at offsets 0 and 4 use bias 32768, scales 0.005°/s and 0.0001274 g. Other bytes are zero per the project's consumed fields. Wire values saturate at the signed-16 numerical limits. |
| 0x300 | 200 Hz | Calibrated fork and shock position in centimillimetres and filtered velocity in mm/s. Requires valid endpoint calibration, valid channels, healthy monitored rails and adjacent samples. |
| 0x301 | 100 Hz | Front/rear pressure in centibar, right lean and nose-up pitch in centidegrees. Requires both brake readings inside the electrical fault limits below, a recent analog scan, healthy monitored rails and an available angle. |
| 0x302 | 25 Hz | Speed in 0.01 km/h, signed course in 0.01° from −180° to below +180°, MSL altitude in 0.1 m, satellite count, fix type. Requires a valid 3D solution and representable values. |

Brake pressure uses the nominal 0.5–4.5 V transfer over 0–100 bar. Those endpoints have tolerance. For example, the Variohm gauge sensor allows 0.5% of span at room temperature, or 20 mV on a 4 V span. The recorder accepts ADC codes 328 through 3850 (a nominal 0.400–4.700 V diagnostic window), then clips the transmitted pressure to 0–100 bar. A sensor at 0.480 V therefore transmits 0 bar and the angle fields remain available. The window includes room-temperature error, temperature shifts and rail variation. At the hot end of the sensor's compensated range, a 65 K shift at 0.15% of span per 10 K is 39 mV each for offset and span. A +1% supply can add another 45 mV at full scale. Errors inside the window can resemble real pressure. Values above 100 bar and endpoint offset can both clip to 100 bar. Raw codes are retained in the analog log. Out-of-window inputs, failed SPI conversions, the sensor fault line, expired samples or invalid attitude still suppress 0x301. Verify the installed sensor at known pressures. [Sensor wiring and part specification](../harness-assembly.md#front-and-rear-brake-pressure)

The fork and shock have 130 mm and 70 mm of installed travel. Measure raw ADC counts at each mechanical endpoint. On the SD card, create SUSP.CAL with one line of four decimal counts separated by commas in this order: fork extended (zero compression), fork fully compressed, shock extended, shock fully compressed. Each value is 0–4095. The two counts for each sensor must differ. Increasing and decreasing sensor directions are supported. This package has no measured bike calibration. SUSP.CAL is read at mount, and readings outside the installed endpoints suppress 0x300. The two brake inputs use the nominal 0.5–4.5 V / 0–100 bar sensor curve and the board's 2:1 divider and 2.5 V reference. Actual pressure and velocity accuracy require bench measurements.

The sender retires a frame buffer after a native completion or confirmed driver idle and bounds the pending queue. Obsolete queued data expires after 20 ms. CAN1 uses the six listed identifiers for outgoing telemetry. For the phone and SD card, local generation continues independently of an acknowledgement on the physical CAN bus. Log kind 14 records locally generated frames. Kind 15 counts queue overflow (1), submission or completion failure (2), expired or low-supply data (3), and initiated bus-off recovery (4). A local frame record does not certify receipt by the ECU. The receiver retains external frames separately.

## GNSS and live phone telemetry

The u-blox NEO-M9N-00B uses UART1 at 38400 8N1. The pod sets UBX output and disables NMEA on the receiver UART, enables NAV-PVT once per measurement, and sets the measurement and navigation rates to 40 ms and 1. Its output stream occupies 25 kbit/s. The configuration lives in RAM. Silence or configuration rejection prompts a retry. The recorder marks non-40 ms epoch spacing, checksum failures, out-of-range epochs and UART errors. The timepulse input records rising edges independently. Actual UTC phase accuracy requires bench measurement.

    python3 tools/read_gnss.py example/synthetic-navigation.bin > navigation.csv

Use the same command on a downloaded segment. The CSV groups position, motion and UTC records by both receiver epoch and local receipt timestamp. Position uses degrees, altitude uses metres above mean sea level, speed uses m/s and course uses degrees. The UTC column contains civil fields, and the signed fractional nanoseconds column is an additive correction. The raw log preserves unavailable solutions and UTC leap-second fields. The BLE encoder withholds a leap-second epoch whose civil fields the phone protocol cannot represent. A stale BLE GPS read fails after one second. A timepulse record does not by itself assign a UTC second to an edge.

In RaceChrono Pro add a RaceChrono DIY Bluetooth LE device, select SV650 Telemetry, and enable GPS and CAN. The service UUID is 0x1ff8. CAN data (0x0001), GPS main (0x0003) and GPS time (0x0004) allow reads and notifications. CAN filter (0x0002) accepts writes with response. The default filter is deny-all. The phone may enable a PID, such as 0x201 for RPM, or request all PIDs. Intervals are per PID. The firmware retains up to 64 explicit filters; the bounded allow-all rate cache can omit additional simultaneous PIDs under saturation. CAN remote and empty data frames are omitted from BLE. The SD logger retains them. Date/hour and main GPS values have matching sync bits. Unavailable DOP values use the protocol sentinel. BLE starts before the SD-card wait. A card is required for recording and parked file retrieval.

The host GATT exercise covers the real service definitions, callbacks, subscription, filter, notifications, reads and reconnect with fixture versions of the transport, clock and queue. It does not exercise a BLE controller, phone, vehicle ECU or real antenna.

## Retrieve a session while parked

1. During initial assembly, install a formatted FAT16/32 card and capture the internal UART0 console at 115200 baud on first successful key creation. Keep the generated per-unit WPA2 passphrase with the pod. The image stores it in NVS. It will not print it on subsequent starts.
2. With the powered pod stopped, wait 30 seconds after startup or the last wheel pulse. Join the SV650-xxxxxx Wi-Fi network with the passphrase. Open http://192.168.4.1/ in a browser. This is a local access point; no internet connection is required.
3. Association asks the recorder to close the current segment and start another. Refresh the index and download a closed Lxxxxxxx.BIN. Recording continues during a healthy transfer. A wheel pulse or card/power fault cuts off further application reads. If a transfer breaks, reconnect when parked and download that file again. Wheel silence can also result from disconnected sensors. Verify actual motion detection on the bike.
4. Use the independent reader on the downloaded file:

       python3 tools/read_log.py SESSION.BIN
       python3 tools/read_log.py SESSION.BIN --csv > session.csv

A damaged tail yields the verified prefix, a diagnostic and exit code 2. Directory files from earlier boots may be incomplete. The index hides the open file, including a segment left open after a card-full error. Old closed segments stay readable if the card remains available. Retrieval of that last segment may require power cycling with the card installed.

## Storage and recovery

The pod uses four-bit SDMMC with a 10 MHz clock ceiling. It never reformats a card on mount failure. Files roll at approximately 64 MiB. Each 512-byte sector contains a session ID, increasing sector number, 1–15 fixed-width events, padding, and a CRC-32 over bytes 0–507. See main/log_format.c and tools/read_log.py for field encodings. The writer batches up to 4 KiB and requests a filesystem sync every 250 ms when dirty. FAT and the card's internal controller determine when data reaches nonvolatile media. The request interval is not a promised power-loss bound.

The power-fail and card-detect inputs latch recording off. An in-flight driver operation may finish. Once the power and card inputs have stayed healthy for a second the device restarts and opens a new filename. A write or sync error stops the writer. It does not overwrite an older ride to free space.

To inspect an immutable, sector-aligned card image whose FAT directory is damaged:

    python3 tools/recover_image.py card.img
    python3 tools/recover_image.py card.img --session HEX_ID --output recovered.BIN

The recovery tool extracts consecutive verified sectors starting at zero. It stops on ambiguous or missing data. It cannot recover unwritten sectors. Its index scales with the number of valid sectors.

## Build and checks

Use ESP-IDF v6.1.1, commit 051e4c4eb20346e043cdd47bc388fde75ff8af63, and Xtensa GCC 15.2.0 (esp-15.2.0_20251204). From the firmware directory with the SDK environment active, run:

    idf.py -B build -D IDF_TARGET=esp32s3 build

The included image/build directory has the boot image, partition table, initial OTA metadata, application, flash offsets and generated sdkconfig.h. The 8 MiB flash layout reserves two equal application slots. The BLE update service writes the inactive slot and the bootloader can roll back a failed trial.

From the firmware directory, the following rebuild the disk test and check the sample:

    python3 checks/check_pinmap.py ../manufacturing/native-netlist.xml
    python3 checks/decoder_checks.py example/synthetic-session.bin
    python3 checks/build_fat_host.py "$IDF_PATH" image/build/config /path/to/host-build
    python3 checks/powercuts.py /path/to/host-build/fat-host /path/to/scratch --fat 32

The card tests use the target FatFs code with a host sector backend; the HTTP tests invoke the target handlers with a local directory and an in-process HTTP response fixture. Neither test runs the radio, card socket or vehicle harness. The CAN2 receiver is covered by the separate tire replay. Radio range, throughput, power interruption on physical flash and installed-system qualification remain open. Installed travel endpoints, pressure accuracy, attitude, actual CAN rates and phone pairing still require measurement.


GNSS, RaceChrono and combined replay checks can be run from the firmware directory:

    python3 checks/gnss_checks.py
    python3 checks/racechrono_checks.py
    python3 checks/gatt_checks.py
    truncate -s 1536M /path/to/new-mixed.img
    mkfs.fat -F 32 /path/to/new-mixed.img
    /path/to/host-build/fat-host /path/to/new-mixed.img mixed-record 1 36748800
    /path/to/host-build/fat-host /path/to/new-mixed.img mixed-verify 1
    fsck.fat -n /path/to/new-mixed.img

Use a fresh disposable regular file for the replay.


Current chassis test entry points, run from the firmware directory:

    python3 checks/chassis_hal_checks.py --log /path/to/chassis-test.bin
    python3 checks/gatt_checks.py
    python3 checks/check_motion_hardware.py ..
    cc -O2 -Wall -Wextra -Werror -Imain main/motion.c main/chassis.c checks/motion_checks.c -lm -o /path/to/motion-check
    /path/to/motion-check /path/to/motion-trace.csv
    python3 checks/chassis_workload.py /path/to/chassis-test.bin /path/to/workload.bin
    truncate -s 2304M /path/to/new-chassis.img
    mkfs.fat -F 32 /path/to/new-chassis.img
    /path/to/host-build/fat-host /path/to/new-chassis.img chassis-record 1 57628800 /path/to/workload.bin
    /path/to/host-build/fat-host /path/to/new-chassis.img chassis-verify 1 /path/to/workload.bin

Use a new regular file for the FAT image and the same host build procedure as above. The axes check needs KiCad's pcbnew Python module. The supplied example is synthetic.

## Front and rear tire temperatures

The external harness design selects two Alsense ALS Tire Wired sensors with the four-position DTM connector. The receiver runs on the separate 500 kbit/s CAN2 bus. Provision each device individually, power-cycle it and confirm its messages before connecting both. Select 11-bit classic CAN, 16 channels, 20 Hz and left-to-right output as viewed looking at the camera. Set the front base ID to 0x300 and the rear to 0x340. The two units can ship with identical addresses. Confirm actual supply current and voltage at both connectors under load.

| AMPSEAL pod pin | Front DTM04-4P mating pin | Rear DTM04-4P mating pin | Function |
|---|---|---|---|
| 29 / 30 | 4 / 3 | — | Front CAN H / CAN L |
| 33 / 34 | — | 4 / 3 | Rear CAN H / CAN L |
| 31 | 2 | 2 | Branched protected nominal 6.3 V |
| 32 | 1 | 1 | Branched ground return |

Use one 120-ohm characteristic-impedance CAN twisted pair per leg and take the supply and return together to each sensor. Design lengths including each sensor’s 0.5 m lead are up to 3 m front and 1.5 m rear. These are proposed harness limits. Measure the finished lengths. The pod lies between the sensors. Leave JP1 open. Fit exactly one 120-ohm termination at each sensor end, using its solder jumper or an external resistor. With power removed the bus should measure about 60 ohms between H and L. Pin 35 has no connection. The tire pair is electrically separate from the ECU CAN1 pair.

Mount facing the tread on the leading side away from brake and exhaust radiation. Orient the broad field across the tread. With a 110-degree field, the manufacturer illustrates a 150 mm flat target at 52 mm distance. The curved tread, steering, suspension travel, debris and bracket geometry determine actual coverage. Sweep a heated target across each wheel; record which sensor channels see the left shoulder, center and right shoulder. Check that brackets, connectors, and service loops clear the wheels, brakes and suspension through steering and suspension travel. Measure tread temperature against a reference target and tune emissivity for the installation. The 16 reported numbers per tire use sensor order, independent of mounting direction.

A 20 MHz MCP2518FD drives the TJA1051 through the board's reset-aware silent gate. CAN2 sends link-layer acknowledgements. Its firmware accepts the eight tire temperature IDs and never sends tire payloads to CAN1. The CAN2 receive clock uses a 1 µs tick. Log kind 16 retains the local uptime estimate, the controller's four-byte little-endian counter, the CAN ID and eight unmodified CAN bytes. Flags 0–3 indicate which of the four readings lie within the rated −40 to 300 °C range. The 16 zones span four individually timestamped messages per wheel. No scan identifier links them. The CSV shows observed exposures separately. Numbers 1–16 match the DBC, while the manual uses channels 0–15.

Run `python3 tools/read_tires.py L0000001.BIN > tires.csv` for one segment. A missing group produces a kind 17 status record after the receiver's 250 ms stale threshold, checked once per second. Missing mask bits 0–3 correspond to front groups 1–4 and 4–7 to rear groups 1–4. Other statuses distinguish malformed frames, SPI errors, RAM integrity faults, full FIFO, timestamp failures, initialization failures and bus errors. Controller recovery can discard buffered frames. An overflow record counts the incident; the number of missing frames is unknown.

## Updating a sealed pod

Use the factory UART pogo interface to load the complete image set into the 8 MiB module before sealing the enclosure. The supplied bootloader enables rollback. At initial provisioning the UART prints a 64-hex-digit per-pod update key. Save it privately in a local file. The separate parked-download Wi-Fi credential serves a different purpose. The firmware package and report contain no device credentials.

Insert a healthy card, power the pod and leave it stationary for at least 30 seconds. Disconnect RaceChrono so the updater can use the single BLE connection. Identify the device address with the host Bluetooth tools. On a computer with Bluetooth and Python, use the included Bleak client with the application binary alone.

    uv run --with bleak==3.1.0 python tools/update_ble.py DEVICE_ADDRESS image/build/sv650_pod.bin --key-file /private/path/pod-update.key

The updater checks the project name, chip target and file checksum before connecting. It authenticates the requested file's length and SHA-256 with the device key and a fresh 16-byte pod challenge. The pod accepts sequential, offset-tagged chunks, checks the complete digest, and uses ESP-IDF to validate the image in the inactive partition. Only then can the client request activation. The recorder flushes and closes its current log, checks wheel inactivity and media health again, selects the image and reboots. A reboot creates a recording gap.

A lost connection cancels an uncommitted transfer. A stalled transfer expires after 30 seconds, and the client starts from byte zero on retry. On its first boot the new image must make the BLE host ready, initialize its update key, create and sync a log on a healthy card, and confirm its running slot within the 30-second startup window. A failed trial returns to the previous validated slot. The updater reconnects and compares the full running ELF fingerprint before reporting success. If reconnection times out, read the running identity again before retrying. A unit with disconnected wheel sensors can appear stationary. Park the motorcycle for the entire update.

The service UUID is 419a0000-85d5-4dcd-aade-0b58f7918cf0. The write, state and identity characteristics use 0001, 0002 and 0003 in the low half of its first UUID field. The 20-byte state contains the protocol version, phase, validated flag, parked-and-ready flag and challenge. The identity is the 32-byte application descriptor ELF SHA-256. The HMAC-SHA256 message is the ASCII bytes of SV650-BLE-OTA-v1, the challenge, a four-byte little-endian image length and the SHA-256 of the complete file. The per-device credential authorizes the image for this pod. Firmware confidentiality and physical tamper resistance are outside this protocol.

firmware/checks/ota_qemu contains a dedicated ESP32-S3 test application. Its simulated motion, card and radio state allow the real OTA library, flash partitions and bootloader to exercise successful and failed first starts. The fixture has an extra data partition for each test payload on 16 MiB of virtual flash. Only the 8 MiB production image/build directory is used for the physical pod.
