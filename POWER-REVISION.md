# Auxiliary sensor power

U33 (TPS7B4253QDDARQ1) takes power from the 6.3 V preregulator at U5/L1 and tracks the same REF5050 setpoint as U6 and U12. Its output and feedback pins share AUX_5V_PRE. This branch feeds the input capacitor C124, the R162 threshold divider and eFuse U30. The protected output still goes to J1-21. C134 provides local input bypass. C135 is the 22 µF, 25 V output capacitor. The DDA exposed pad and eight plated thermal holes connect to ground.

With four primary sensors allocated 200 mA total, U6 has 100 mA remaining before internal loads. The earlier arrangement placed at least 345 mA on U6 when U30 reached its current limit. Now an auxiliary load of 159 mA leaves U33 approximately 141 mA for its local divider and margin. The 145–159 mA eFuse test range is for the specified ILIM resistor and datasheet test conditions. The design retains a shared preregulator, ground and tracking reference. A fault applied directly to the primary rail or an overload of a primary branch can still disturb the ADC reference.

The revised copper model using the specified 15.2 µm inner copper and actual layer spacing at 20 °C gives 54.9 mΩ from L1.2 to U33.8, 102.1 mΩ from U33.1 to U30.1, and 47.7 mΩ from U30.10 to J1-21. At 159 mA the last two traces drop 23.8 mV together, excluding the eFuse, contacts and return. At 100 °C the same copper estimate is about 31.3 mV. With 6.3 V locally and a 5.0 V output, U33 dissipates about 0.21 W at that current while U30 limits. Board and enclosure temperature, eFuse fault cycling and ceramic capacitance under bias need physical verification.

On a current-limited bench supply, measure C134 and C135 across their local ground pads. Expect about 6.3 V and 5.0 V respectively. Load the four primary ports to their combined allocation. Apply an AUX load ramp at J1-21 and capture U30 input and output, C17 (primary), U11.6 (setpoint) and the ADC reference on the same trigger. At the AUX limit, expect U30 output to collapse or cycle while C135 stays near 5 V and the primary rail stays in regulation. Test with representative cable capacitance, at the supply limits and hot. Record the actual current and recovery waveform. See the [TI tracker datasheet](https://www.ti.com/lit/ds/symlink/tps7b4253-q1.pdf) and [TI eFuse datasheet](https://www.ti.com/lit/ds/symlink/tps2662.pdf).

The auxiliary feed uses the inner distribution layer and back copper. The revision adds one 0.30 mm routing via. At 159 mA the previous 149.5 mΩ feed cost 7.5 mV more than this one at 20 °C. The independent EMC analyzer now clears its reference-plane error on AUX_5V_PRE. It reports new reference-coverage warnings on TIRE_CAN_L and TIRE_CAN_TX_ENABLE. Their routed signals and projected ground coverage on In1 are unchanged. The adjacent distribution-layer copper changed. Check bus errors and waveforms with both tire sensors and the intended harness. The [prototype review](https://artifact.harm.org/c20rq3/index.html) contains the native checks, both analyzer runs and the before/after copper model.

## Primary sensor voltage at the AMPSEAL

The four primary ports share U6 and a total external allocation of 200 mA. The brake-sensor interface specifies 0–100 bar and a 0.5–4.5 V signal. The fitted transducer is unknown. The four-port envelope below retains the full allocation. The brake-transducer load case at the end of this note applies a specific candidate’s current rating. The requirement is 4.950–5.050 V. Measure each supply against its own return. J1-11 to J1-13, the front brake transducer, has the least modeled DC margin.

| Sensor | Supply / return | Maximum modeled feed drop at 100 °C | Ground sensitivity at 100 °C | Remaining low-side margin in the 2 A ground-current scenario |
| --- | --- | ---: | ---: | ---: |
| Fork travel | J1-5 / J1-7 | 14.74 mV | 3.88 mV/A | 15.26 mV |
| Shock travel | J1-8 / J1-10 | 18.02 mV | 4.02 mV/A | 11.71 mV |
| Front brake | J1-11 / J1-13 | 21.67 mV | 4.14 mV/A | 7.81 mV |
| Rear brake | J1-14 / J1-16 | 11.97 mV | 3.87 mV/A | 18.05 mV |

The steady-state model uses the released copper geometry and the stack dimensions above. It takes the worst distribution of the four external loads at 200 mA total. Since the copper network is linear and each port current is nonnegative, testing the four corners with all 200 mA in one port bounds any current split. It allows a further 1 mA for the four on-board resistor branches. With 50 mA at each connector supply, the front brake feed alone drops 16.57 mV at 100 °C before the on-board loads.

U11's high-grade REF5050IDR contributes 2.5 mV initial accuracy and up to 2.475 mV over its full 165 °C drift box. The calculation allows another 0.32 mV for line regulation, 2.5 mV for reference load regulation using the datasheet test limit, 0.45 mV for hot setpoint copper at a conservative 10 mA, and 4 mV for U6 tracking. These terms total 12.24 mV. The tracking specification requires local U6 input voltage more than 1 V above its setpoint. Confirm that condition at C16 under load. The reference load-regulation specification uses VIN equal to VOUT + 0.75 V. Verify actual behavior at the board operating point. [TI REF50xx electrical characteristics, §6.5](https://www.ti.com/lit/ds/symlink/ref50.pdf) · [TI TPS7B4253-Q1 electrical characteristics, §5.5](https://www.ti.com/lit/ds/symlink/tps7b4253-q1.pdf)

The ground calculation evaluates each sensor return relative to U11 pin 4. It allows current transfer between any two of the 275 modeled pad locations on the ground net. For simultaneous loads, the range of transfer coefficients bounds the voltage change per ampere of total injected ground current, with equal total current removed. At the illustrative 2 A aggregate, J1-13 can shift by 8.27 mV. The 2 A harness fuse does not establish that current bound inside the converters. Copper temperature is assumed uniform. The two mesh resolutions differ by up to 0.24 mV in the tabulated margins. The [board hash and transfer matrices](manufacturing/primary-sensor-power.json) give the inputs for other load splits.

The former REF5050AIDR had a 0.1% initial specification and an 8 ppm/°C maximum temperature coefficient. The high grade uses 0.05% and 3 ppm/°C, recovering 6.625 mV without changing the land pattern or copper. At J1-11 the modeled lower bound is 4.9578 V under those assumptions. The 7.81 mV remaining is smaller than the drop from an additional 40 mΩ at 200 mA. Connector and harness resistance, production copper variation, reference hysteresis and aging, ripple, and transients require measurement. The table covers PCB pad voltages. Measure at the mated sensor as well to establish the installed voltage.

During bring-up, use a current-limited electronic load or dummy resistor. Record J1-11 to J1-13 first at no load, then 200 mA with the other primary ports unloaded. Repeat with 50 mA on each and at 9 V and 16 V input, with the logger and radios working. Record U11 pin 6 against U11 pin 4, U6 output against pin 4 of U11, the connector pair, and the mating harness end. Probe DC with a calibrated meter and ripple with a short ground connection or differential probe. Repeat hot within component ratings. The prototype passes this voltage requirement only when the measured uncertainty interval lies within 4.950–5.050 V over the declared operating conditions.

## Brake transducer and loom load case

The Variohm 100 bar candidate in the [harness guide](harness-assembly.md#front-and-rear-brake-pressure) limits the current on either brake branch to 11 mA in the model. The fork and shock can still draw the balance of the 200 mA external allocation. For each port, sum the four transfer resistances in [the released copper model](manufacturing/primary-sensor-power.json) times their respective currents. To maximize the drop, allocate current to the largest transfer coefficient first, subject to the two brake caps and the shared limit. Add the existing 1 mA on-board branch bound. The front brake worst case on the finer mesh allocates 11 mA to the front brake and 189 mA to the shock. This includes the effect of other sensors on the common trace.

| 100 °C copper, 2 A ground-transfer case | Front brake | Rear brake |
|---|---:|---:|
| Maximum feed drop to the J1 pad | 18.20 mV | 11.97 mV |
| Ground shift allowance | 8.27 mV | 7.74 mV |
| Reference, tracking and setpoint allowance | 12.24 mV | 12.24 mV |
| Loom loss, 11 mA × 0.20 Ω | 2.20 mV | 2.20 mV |
| Modeled sensor-end minimum | 4.9591 V | 4.9659 V |

The table uses the more conservative result of the two released meshes and sums the worst terms independently. For the upper side, ignoring the beneficial positive feed drop gives at most 5.0206 V and 5.0200 V respectively under the same assumptions. The front has about 9.1 mV left for unmodeled effects at the low end. The 39 mΩ result in the [copper review](https://artifact.harm.org/0gxgdc/index.html) still applies to a generic 200 mA front load at the stated ground-current corner. It does not describe the loom allowance for an 11 mA transducer. The substrate, harness and installed sensor have not been measured.
