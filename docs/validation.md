# Integration and Commissioning

> Technical documentation derived from the final SPECTER capstone report (November 2026). Design values and command limits are not calibrated performance ratings.

## Initial observations

In the first bench checks after assembly, we verified the PING/PONG serial exchange between the STM32 and ESP32-S3. On the bench harness, the loaded generation-axis stepper moved smoothly at 50 full steps/s. When repeating these checks, record the wiring profile, firmware revision, fixture setup, and load conditions for each run. [5, 8]

The firmware accepts nominal setpoints up to 9 V DC and 500 mA DC. It also accepts AC frequencies from 100 Hz to 50 kHz. These are software limits. To assess electrical accuracy, positioning repeatability, and fault classification, the next bench tests need calibrated instruments, known dummy loads, and defined pass/fail tolerances. [5]

Complete instrument logs, timestamped console captures, and an end-to-end validation dataset are still pending. The commissioning worksheet in Chapter 6 lists tests T-01 through T-09 and provides fields for recording measured results.

## Commissioning sequence

| Stage | Check and record |
| --- | --- |
| 1 Power | Confirm rail voltages and polarity, then check under representative loads. Record input current and any heating. |
| 2 Digital links | Confirm USB enumeration, PING/PONG and relay selection with the DUT disconnected. |
| 3 DC voltage and current | Use a known load, DMM and low stimulus. Compare requested value, independent reading and ADC-derived value. Check the grounded current reference before trusting converted current. |
| 4 AC waveform | Use a scope and rated dummy load. Record frequency, amplitude, ADC RMS, sample rate and any alias or saturation warning. |
| 5 Motion | Check each axis separately. Record its direction, usable range, and return error. Then verify the park clearance and Z contact on the assembled fixture. |
| 6 Integrated test | Compare a known-good path with a controlled fault fixture. Record pad IDs, reference response, instrument readings and the observed difference. |

## Power-off checks

1.  With power removed, inspect the solder joints, connector polarity, and wire insulation. Check the 24 V supply and the downstream 12 V, 9 V, and 5 V assignments against the actual supply revision.

2.  Check continuity from STM32 PA2 to ESP32 GPIO44 (RX), from ESP32 GPIO43 (TX) to STM32 PA3, and across the common ground. Verify that no 5 V logic is applied to the 3.3 V UART pins.

3.  Trace ESP32 GPIO5, GPIO6, and GPIO7 to the AC, DC current, and DC voltage relay driver inputs. Trace STM32 PB0, PB1, and PB2 to the measurement relay drivers. Verify the active-high assumption against the physical circuit.

4.  Check MCP4725 SDA/SCL, AD9833 DATA/CLK/FSYNC, MCP33131 SPI/CNV, TMUX selection and supply/reference voltages; confirm DAC I2C address 0x60.

5.  Before motor power, verify each Raspberry Pi BCM signal against the printed physical pin table, check driver-input compatibility and motor supply ratings; keep motor windings isolated from Pi GPIO.

## Firmware bring-up

1.  Flash matching ESP32 AllInOne and STM32 Voltage_Fixed source, and confirm both enumerate/boot; use USB CDC from Pi to STM32 and 115200 baud, 8N1.

2.  Send p; verify PING SENT and ESP32 PONG. If PONG is missing, confirm UART wiring, ground and USART0/USART2 pin mapping.

3.  Disconnect the DUT and send 0. Verify that both sets of relays are off. Use a meter to confirm that no unexpected voltage or current remains at the outputs.

4.  In voltage mode first apply v 0, measure ADC zero and use vzero only after confirming physical zero; apply a known low-voltage stimulus through a rated dummy load; measure with DMM.

5.  Enter vcal <DMM actual reading>, not the requested setpoint, if calibration is needed. Document voltage error over multiple safe setpoints and confirm zero again on exit.

## DC current, AC waveform and ADC tests

1.  For DC current, start at a low setting such as i 10 into a suitable known load. Measure actual current using a trusted instrument or series shunt and observe component temperature.

2.  Do not begin at 500 mA. Increase in controlled steps only after validating load compliance, analog current regulation, current limiting and MOSFET heat dissipation.

3.  For AC, select 100–400 Hz at a low raw level, such as a 400 1. Use an oscilloscope to check the sine-wave frequency and amplitude across an appropriate dummy load.

4.  Test representative higher frequencies only after verifying waveform integrity and analog bandwidth. Compare measured frequency and RMS voltage against calibrated instruments; AC step is not current in mA.

5.  Compare STM32 ADC measured data (mean, min/max, RMS, sampling rate, saturation warnings) against oscilloscope/DMM observations and record the load/measurement conditions.

## Motor and integrated tests

1.  Run motor service in default SIMULATION mode, use /motion/reference after selecting a known software origin and /motion/run with a fixed seed; confirm five waypoint events and return origin in JSONL history.

2.  In actual hardware mode, remove probes from the PCB, physically reference the origin, verify that Y=0 is a safe retraction position and test each axis at short travel.

3.  Use the measured displacement to verify the actual steps per millimeter. Check positive travel direction, driver polarity, mechanical stops, and belt backlash. Confirm that the moving parts clear one another.

4.  Perform controlled scan with no electrical output. Confirm five points, stage-to-stage separation, final return and actual physical displacement before installing contact probes.

5.  Only then perform a supervised integrated test: move with electrical output OFF, establish contact, enable test source, record measurement, send STOP, retract probes, and move to the next point.

## Commissioning worksheet — results not recorded in final report

| Test ID | Stimulus / setup | Expected observation | Measured Result |
| --- | --- | --- | --- |
| T-01 | STM32/ESP32 PING | ESP32 PONG received | TBD |
| T-02 | 0 / STOP | Relay outputs off, probe output safe | TBD |
| T-03 | v 1.00 into dummy load | DMM and ADC agree within calibrated tolerance | TBD |
| T-04 | i 10 into rated load | Measured DC current close to programmed value | TBD |
| T-05 | a 400 1 into a dummy load | Sine wave at the expected frequency | TBD |
| T-06 | Motor simulation /motion/run seed=12 | Five points and origin logged | TBD |
| T-07 | Motor short travel clearance test | No collision / direction correct | TBD |
| T-08 | Disconnect UART under safe dummy load | Output de-energizes per firmware timeout | TBD |
| T-09 | Deliberately altered known-good test node (safe) | Response departs from known-good baseline | TBD |

Note on T-09: never deliberately short an energized PCB or bypass protection circuits to simulate a fault. Use a safe bench fixture with controlled resistor/component substitution or an unpowered test network instead.

## Fault observations and evidence

| Potential fault | What can be checked | What additional evidence is required |
| --- | --- | --- |
| Open trace / missing continuity | Absence of the expected response at a downstream node | Known safe path topology and reference response |
| Short between rails or nets | Unexpected current draw or voltage collapse at limited stimulus | Independent short-circuit protection and a resistance/current limit check |
| Wrong component / damaged stage | Difference in DC gain, bias, level or AC waveform | Baseline waveform/expected transfer function and tolerances |
| Incorrect bias/voltage regulator | Measured DC level outside acceptable window | DUT supply condition and instrument-calibrated reading |
| Frequency-dependent fault | Abnormal amplitude/shape at known AC frequency | Oscilloscope / calibrated bandwidth and known-good output |
| Thermal hot spot | Thermal imaging could localize heating | Thermal camera processing pipeline (planned for future integration) |

## Limitations and next steps

The next bench tests should calibrate the DC voltage and current paths against traceable instruments, measure the AC bandwidth, and check positioning repeatability and clearances across the working area. Testing known-good boards and controlled fault fixtures will show which faults the prototype can detect. The frame already has a mount for a camera, which can be used when camera-to-probe registration is added. [4–8]

The prototype includes the STM32 and ESP32-S3 firmware, board interconnect documentation, USB console, Raspberry Pi CSV logger, and motion service. Thermal-camera processing, automatic probe-contact sensing, physical homing endstops, calibrated AC current readback, and autonomous netlist fault classification are outside the current build. The firmware provides the end-to-end control flow. Full bench testing is needed to quantify hardware accuracy.

During full validation, each test run should log the nominal setpoint, independent DMM or oscilloscope reading, STM32 readback, measured error, load value, ambient/component temperature, frequency, and date so that pass/fail results are grounded in reproducible physical measurements.
