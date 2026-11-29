# SV650 telemetry pod harness

Use the numbered contacts in io-map.csv, viewed and keyed as shown in the TE drawings. The pod uses a black 35-position 1-776163-1 right-angle gold header. The mating harness housing is the black standard-wire 776164-1, with key slots 6 and 20. The fully wired harness uses 34 contacts. Position 35 stays empty.

| Item | Exact part | Use |
|---|---|---|
| Mating plug | TE 776164-1 | One per pod |
| Loose-piece receptacle contact | TE 770854-3 | Gold contact to match the gold header. Use one per populated cavity. |
| Standard-wire seal plug | TE 770678-1 | For an unused cavity only if its diaphragm has been pierced. Leave an intact unused diaphragm in place. |
| Hand crimper | TE 58529-1 | Applicator option in the TE AMPSEAL catalog for this contact family. Inspect conductor and insulation crimps to TE 114-16016 for the actual wire. |

Specify 20 AWG stranded automotive wire at the receptacle with 1.7–2.7 mm insulation outside diameter. The contact accepts 16–20 AWG. Measure the chosen wire jacket before assembly. Run a separate 120-ohm differential twisted pair on each CAN harness leg, with the specified wire size and insulation at the AMPSEAL contacts. Preserve the tire sensors' supplied leads and connector terminations at their ends. Make supply/return branches outside the plug. One wire enters each terminal. Keep the rear wire seals free of jacket damage. The plug mates geometrically in CAD. Actual contact retention, crimp dimensions, seal performance, fully populated bundle clearance and harness continuity require inspection on the built assembly.

The pod's CAN1 connects to the ECU. Its dedicated CAN2 runs between the front and rear tire sensors through the pod. J1 pin 3 has its own 2 A fused switched feed. Use the destination and return for each sensor in io-map.csv. See firmware/README.md for both sensor-end connector pinouts, termination and setup.

Manufacturer sources: [housing](https://www.te.com/en/product-776164-1.html), [loose-piece contact](https://www.te.com/en/product-770854-3.html), [seal plug](https://www.te.com/en/product-770678-1.html), [crimp tooling](https://www.te.com/content/dam/te-com/documents/industrial-and-commercial-transportation/global/ict-ampseal-cat-a4-en.pdf). The source project retains TE 114-16016 Rev S3 and drawing 2293782 Rev E5.

## Front and rear brake pressure

The electrical design example uses Variohm EPT3100-M10x1-10000-B-5-A. This is the catalogued 100 bar gauge, 5 V ratiometric, 0.5–4.5 V version with a 600 mm cable. Variohm lists braking circuits among the applications. This is a candidate for the SV650 installation. Verify the actual hydraulic port, seat, seal, pressure rating and fluid compatibility before specifying a fitting. The hydraulic connection is independent of the electrical fit. [Variohm product information](https://www.variohm.com/products/pressure-sensors/pressure-sensors/ept3100) · [Manufacturer datasheet and cable colours](https://media.distrelec.com/Web/Downloads/_t/ds/Variohm_EPT3100_eng_tds.pdf)

| Cable lead | Front AMPSEAL | Rear AMPSEAL |
|---|---|---|
| Red, +5 V | J1-11 | J1-14 |
| White, pressure signal | J1-12 | J1-15 |
| Black, sensor return | J1-13 | J1-16 |

The transmitter draws less than 10 mA. Allow 11 mA per brake branch including signal loading by the pod's 20 kΩ divider. Use 0.20 Ω as the worked maximum **hot** supply-plus-return loop resistance, including the sensor pigtail, extensions, splices and mated contacts. At 11 mA the resulting loss is at most 2.2 mV. Before connecting the sensor, Kelvin-measure each finished leg from end to end and sum both resistances. Include the integral lead resistance from its specification or a loaded voltage measurement. Account for the hot resistance when measuring cold. During bring-up also measure supply against local return at the sensor end and check the logged ADC codes at zero and a known pressure. The [power budget](POWER-REVISION.md#brake-transducer-and-loom-load-case) gives the expected margins.

## Wheel pickups

Use J1-23 supply, J1-24 signal and J1-25 return for the front pickup. Use J1-26 supply, J1-27 signal and J1-28 return for the rear. The board supplies each pickup independently at nominal 6.3 V and provides the open-collector pull-up. Identify sensor leads from the selected part's drawing. The ZF GS100502 candidate has brown supply, black output and blue ground per the manufacturer's wiring diagram. Confirm lead markings before assembly. Record actual pulses per full rotation and loaded rollout for each wheel using the wheel calibration procedure in the [firmware guide](firmware/README.md). The supplied speed decoder accepts those four measurements.


## GNSS antenna

J2 supplies an active antenna over the SMA center contact when the NEO-M9N asserts LNA_EN. The nominal supply is 3.3 V. The 10 Ω series resistor drops 0.20 V at 20 mA before cable and switch losses. U10 limits a short to 75 mA typical (50–100 mA under TI’s stated test conditions). Its fault output has a pull-up and no connection to the MCU. J2’s shield is the return. Select an antenna whose operating voltage includes the voltage at its end of the cable. [TI switch datasheet, electrical characteristics](https://www.ti.com/lit/ds/symlink/tps2553-q1.pdf)
