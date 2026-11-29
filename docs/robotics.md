# Dual-Probe Robotics and Mechanical Design

> Technical documentation derived from the final SPECTER capstone report (November 2026). Design values and command limits are not calibrated performance ratings.

## Mechanical assembly

![Robot CAD](../robot-cad.png)

The mechanical platform houses two independent probe stages—one for stimulus generation and one for measurement. Each stage moves horizontally along a main X rail and a perpendicular Y cross rail driven by geared stepper motors and ULN2003 driver boards, while a vertically guided Z slider lowers the spring-loaded test probe onto the target pad via an SG90 servo and horn-and-follower linkage. [4]

The frame includes an overhead camera mount for future visual alignment. Camera-to-probe registration has yet to be implemented. The CAD model specifies a P75-E2 probe slider, but the bench mockups used a P75-B1 probe. Check the fitted tip and its vertical travel before running automated contact routines. [4, 5, 8]

## Design dimensions

| Assembly | Recorded design |
| --- | --- |
| Enclosure | 150 × 150 × 104 mm outer size, with 5 mm sidewalls and fused PCB supports. |
| DUT foundation | 150 × 150 × 48 mm integrated structure with four 40 mm pillars. Secure the DUT to a suitable fixture. |
| X and Y stages | 230 mm long rails and 112 mm cross rails. These are component lengths. Measure actual travel. |
| Belt drive | GT2 belt, 2 mm pitch, 20-tooth printed pulley and printed idler. Nominally 40 mm belt travel per pulley revolution. |
| Print inventory | 47 3D-printed robot parts (excluding the enclosure and camera mount components). |

## Physical bench harness — header pins

| Stepper | IN1 | IN2 | IN3 | IN4 |
| --- | --- | --- | --- | --- |
| GEN_X | 11 | 13 | 15 | 7 |
| MEAS_X | 31 | 32 | 36 | 38 |
| GEN_Y | 16 | 18 | 22 | 29 |
| MEAS_Y | 40 | 35 | 37 | 26 |

For vertical actuation, GEN_Z is wired to physical pin 12 (BCM18) and MEAS_Z to physical pin 33 (BCM13). The external motor and servo supply must share a common ground reference with the Raspberry Pi (such as physical pin 6), while each servo draws power from its own rated rail and receives an independent PWM signal. [4, 8]

To help prevent collisions, raise both Z probes and retract both Y carriages toward their drive gears before moving along X. The motion order is GEN_X, MEAS_X, GEN_Y, then MEAS_Y. Lower the Z probes only after both heads reach their horizontal targets. The CAD overlap estimate, the 96.8 mm overlap target, and the service limits differ slightly, so check the travel endpoints and the clearance between the heads on the assembled frame.

Because the motion controller tracks position simply by counting commanded steps from a manually set origin, there are no limit switches for automatic homing or encoders for missed-step detection; if an axis stalls or power is lost, the stage has to be manually re-referenced. During bench tests, the generation axis jogged smoothly at 50 full steps/s under load but stalled at 100 full steps/s, showing that safe speed and travel limits should be tuned individually for each loaded axis. [4, 5, 8]

## Companion motion-service mapping — different from bench harness

| Axis | IN1 BCM/physical | IN2 BCM/physical | IN3 BCM/physical | IN4 BCM/physical | Travel limit |
| --- | --- | --- | --- | --- | --- |
| GEN_X | 17 / 11 | 18 / 12 | 27 / 13 | 22 / 15 | 185 mm |
| MEAS_X | 23 / 16 | 24 / 18 | 25 / 22 | 4 / 7 | 185 mm |
| GEN_Y | 5 / 29 | 6 / 31 | 13 / 33 | 19 / 35 | 7.5 mm |
| MEAS_Y | 12 / 32 | 16 / 36 | 20 / 38 | 21 / 40 | 7.5 mm |

**Do not enable live GPIO until the pin map matches the physical assembly.**

The companion motion service assigns physical pins 12 and 33 to stepper coils by default. The bench harness uses those pins for the Z servos. Keep the motion service in simulation mode until its GPIO map matches the physical wiring. [5, 8]

The Raspberry Pi uses 3.3 V GPIO logic. Use motor drivers with compatible inputs and power them from a separate motor rail rated for the coil current. The motion script uses a four-phase half-step sequence for unipolar drivers such as ULN2003 modules. STEP/DIR bipolar drivers use a different interface.

## Motion algorithm and software limits

Each stepper axis is driven through four phase inputs using an 8-state half-step sequence (1000 → 1100 → 0100 → 0110 → 0010 → 0011 → 0001 → 1001, reversed for opposite travel). By default, the script uses 100 half-steps/mm with a 1 ms step delay and software travel bounds of 185 mm on X and 7.5 mm on Y.

At 100 half-steps/mm, the software limits correspond to 18,500 half-steps on X and 750 half-steps on Y. Since motion is open-loop and coils are de-energized after each move, these values represent commanded step counts rather than closed-loop physical accuracy, and freely backdrivable axes may shift if bumped.

The companion motion service drives GEN_X, MEAS_X, GEN_Y, and MEAS_Y through a safe-order routine that retracts both Y axes to the Y = 0 clearance position before moving X, then advances Y to the target. This clearance assumption must be checked physically on the gantry before running live hardware. In scan mode, the service steps through five bounded pseudorandom points, logs each waypoint, and returns to the software (0,0) origin.

Motion events are appended to ~/specter_motion_history.jsonl with UTC timestamps, event names, half-step counters, estimated positions, and job IDs. The service listens on HTTP port 8767 with endpoints GET /motion/status, GET /motion/history, and POST /motion/reference, /motion/move, /motion/run, /motion/reset, and /motion/stop. It starts in simulation mode by default and requires setting SPECTER_GPIO_CONFIRMED=YES to enable physical GPIO output.

## Reference, reset and stop

Reference (/motion/reference) simply labels the stage's current physical position as software (0,0); it does not drive the axes toward a limit switch.

Reset (/motion/reset) commands the axes back to step count zero using internal counters. If steps were missed or motion was interrupted, this may not line up with the true physical origin.

Motor STOP (/motion/stop) halts the motion thread and turns off all stepper coil outputs, but it does not send an electrical STOP command to the STM32. Both subsystems must be stopped independently, backed by a physical power cutoff.

## Commissioning

1.  Run motor service in default SIMULATION mode, use /motion/reference after selecting a known software origin and /motion/run with a fixed seed; confirm five waypoint events and return origin in JSONL history.

2.  In actual hardware mode, remove probes from the PCB, physically reference the origin, verify that Y=0 is a safe retraction position and test each axis at short travel.

3.  Use the measured displacement to verify the actual steps per millimeter. Check positive travel direction, driver polarity, mechanical stops, and belt backlash. Confirm that the moving parts clear one another.

4.  Perform controlled scan with no electrical output. Confirm five points, stage-to-stage separation, final return and actual physical displacement before installing contact probes.

5.  Only then perform a supervised integrated test: move with electrical output OFF, establish contact, enable test source, record measurement, send STOP, retract probes, and move to the next point.
