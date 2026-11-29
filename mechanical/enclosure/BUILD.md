# SV650 telemetry pod enclosure fit prototype

Extract [the populated STEP models](populated-assembly.zip) and open `assembled-enclosure.step` for the sleeve, removable carrier, PCB, populated parts, coax clearance, PCB spacers, closure screws and nuts. The orange coax solid represents clearance, including conservative connector and boot diameters. The model omits the external harness, antenna, frame bracket, cable tie, four AMPSEAL fasteners and elastomer seals. The board's connector mating datum defines the front panel. All dimensions are in mm.

## Fit with the revised power board

The KiCad export contains all 309 fitted board references, including U33 and both hand-fit connectors. The closed assembly measures 152 × 160.3 × 70 mm. The nearest modeled board part to the internal coax is U3 at 8.03 mm. The radio antenna region is 22.96 mm from the coax, the nearest modeled metal when H2 uses the specified polymer hardware.

The AMPSEAL latch catches the panel during straight insertion. The tilted installation path cleared it by only 0.122 mm nominal across 698 sampled poses. That small gap needs a physical fit check with the fabricated carrier and connector. The seated connector model overlaps the sealing face by 0.75 mm at the gasket. Verify compression and fastener engagement on the prototype.

## Fabricated parts

| File | Quantity | Fabrication detail |
| --- | ---: | --- |
| sleeve.step | 1 | One-piece nonconductive sleeve with closed rear, two sets of drawer guides and four external feet. Machine and inspect the seal landing and groove after prototype fabrication. |
| front-carrier.step | 1 | Nonconductive front plate and tray. Use the existing TE aperture, latch relief and 3.00 mm connector web. The six-mm perimeter stiffens the closure. |
| coax-bridge.step | 1 | Nonconductive bridge. Two M3 × 8 socket screws enter the blind tapped posts. Finished M3 × 0.5 threads are required at the 2.50 mm pilots. Restrain the pigtail with a narrow nonconductive tie through slots on either side of the cable. |
| pcb-spacer-tap-M2_5.step | 4 | Flanged spacer seated from the tray underside. Tap the 2.05 mm pilot M2.5 × 0.45. The 3.05 mm shoulder locates the PCB. The model gives 6.00 mm between tray and board. Use a nonconductive spacer and screw at H2 next to the BLE antenna. |

For an initial fit build use nonconductive engineering polymer, without carbon fiber or conductive coatings. PA12 is a prototype material choice. Sealing-surface finish, permeability, wall stiffness, compatibility with vehicle fluids, temperature cycling and screw retention need qualification for the production material and process. The nominal body fits a 152 × 147.05 × 70 envelope including mounting feet and front flange. Allow 160.30 mm overall length with the bare AMPSEAL header. Keep space for the mating harness, release latch and cable bends. Bolt the feet to a rigid frame bracket using the 140 × 75 rectangular pattern, four Ø5.50 clearance holes. The actual bike bracket and cowl clearance require fit-up.

## Purchased parts and assembly

- Four M2.5 × 5 socket-head PCB screws, head Ø4.50 maximum, installed from the component side. At H2 use PEEK hardware. The screw and tapped spacer replace a tall M3 nut that hit the header. Align the flat on the spacer flange with the flat in the tray recess to prevent rotation during tightening. A conductive bracket or fastener near the antenna requires a new radio clearance check.
- Twelve M3 × 20 closure screws and twelve 5.5 mm across-flats metal nuts, 4.0 mm tall maximum. Insert the nuts into the exterior hex pockets. The fastener holes lie outside the O-ring. Tighten evenly against the molded stops. Determine production torque and retention by test on the chosen polymer.
- One continuous 106 × 2 mm nitrile 70A O-ring. A candidate is WRKR ORS-metric-106x2-NBR70. Inspect finish, flash and damage. The gland is 2.80 ±0.06 wide, 1.50 ±0.03 deep, with groove root radius up to 0.12. The tolerance study assumes at most 0.06 additional assembled flange separation. Inspect after assembly and thermal cycling. The cap and carrier use PCB STEP coordinates.
- One Amphenol RF 095-902-570-006, right-angle SMA plug to IP67 bulkhead jack on RG-316. The 3 mm panel has a Ø6.60 opening with 6.10 flat-to-opposite dimension. Fit the supplied O-ring, washer and nut per the supplier drawing. Use the jack flange's actual stops to confirm usable 3 mm thread engagement. Route the cable over the bridge at Z = 15 in the nominal board frame. The candidate routes use 18 mm bend radii. Check bend, assembled boot clearances and retention with the received cable. Allow at most 341 mm of additional external cable to stay within 500 mm total even with the longest tolerance pigtail.
- Four TE header thread-forming screws, 2.5 mm DELTA-PT or qualified equivalent. At a 3.00 mm web, a 10 mm screw gives about 7 mm engagement. TE's published torque validation uses a 12 mm screw in a 4.75 mm web. Check thread depth, pullout, achieved gasket compression and torque on the actual 3 mm assembly before adopting a production torque. Use the TE cross pattern.

Remove the cable bridge and all four spacers before introducing the populated PCB. Raise the rear of the PCB to pass the AMPSEAL latch through the panel, then level it as the flange approaches the sealing face. Fit the spacers from below and attach the PCB after the header is flush. Install the coax, bridge and tie. Load the microSD card before closing the sleeve. The populated carrier enters the sleeve on the side guides with both connectors already on the front plate. The exterior sleeve has no service opening for the card. Remove the carrier for dry bench service.

The mounted device needs a physical fit and sealing test, thermal and vibration tests, an RF reception test with the actual cowl and a bench check with the chosen harness. An IP-rated purchased cable assembly alone cannot establish the completed enclosure rating.

## Source drawings

- [TE 35-position header and customer drawing](https://www.te.com/en/product-1-776163-1.html), application specification 114-16016 revision S3, figures 14 and 15.
- [Amphenol RF 095-902-570-006](https://www.amphenolrf.com/en-us/part/095-902-570-006/9372/) and [95-902-570 series customer drawing](https://www.amphenolrf.com/en-us/assets/file/4068761521/).
- [WRKR 106 × 2 mm NBR70 ring dimensions and tolerances](https://o-ringseal.com/o-ring/106x2/nbr/70/).
