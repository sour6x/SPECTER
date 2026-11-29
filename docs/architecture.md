# SPECTER — System Architecture

> Technical documentation derived from the final SPECTER capstone report (November 2026). Design values and command limits are not calibrated performance ratings.

## Overview

A manual PCB check starts at a test pad. The operator applies a known voltage or current and checks the response with a multimeter or oscilloscope. Repeating that process across many pads makes it hard to keep probe contact consistent. We built SPECTER with two movable probes so the same setup can apply a stimulus and read the response. One probe supplies the signal and the other measures the circuit’s response. The operator can compare the reading with a known-good board, an expected value from the schematic, or a bench instrument reading.

Design and fabricate three PCBs for power distribution, programmable stimulus generation, and signal measurement.

Build a two-head positioning stage that places the probes on selected pads before the stimulus is switched on.

Record each reading with its test mode, setpoint, and commanded probe coordinates.

SPECTER is structured around three custom printed circuit boards—Power (PCB1), Generator (PCB2), and Measurement (PCB3)—supervised by a Raspberry Pi 4B. A 24 V bench supply feeds PCB1, which steps down and distributes all the regulated logic, analog, and motor rails needed by the rest of the hardware. When the operator issues a test command from the Raspberry Pi, it is sent over USB to the STM32F446 on PCB3. The STM32 then forwards the requested mode and setpoint over UART to the ESP32-S3 on PCB2, which configures the appropriate DC or AC stimulus path and routes it to the generation probe. Across the DUT, current tests require a closed return loop and voltage checks require a shared ground reference. The returning signal is captured by the measurement probe, routed through the active conditioning branch on PCB3, digitized by the external 16-bit ADC, and sent back to the Raspberry Pi for display and logging.

## System block diagram

![System architecture](../system-architecture.png)

| Subsystem | Receives | Does | Delivers |
| --- | --- | --- | --- |
| PCB1 Power | 24 V bench supply | Protects the input and regulates supply rails | 5.1 V, 5 V, +12 V, -12 V and motor branch |
| PCB2 Generator | Mode and setpoint from STM32 | Generates the selected DC or AC stimulus | Signal to the generation probe |
| PCB3 Measurement | Electrical response and test command | Selects, conditions and digitizes the signal | Measurements and status to the Pi |
| Raspberry Pi 4B | Operator inputs and serial data | Coordinates commands, logging and motion | Control signals and stored data |
| Dual probe robot | Axis and servo commands | Positions two contacts on the DUT | Stimulus and sense contact points |

## Interfaces

| Origin | Destination | Signal / mode |
| --- | --- | --- |
| Pi USB-A | STM32 PCB USB-C | USB CDC ACM, 115200 baud serial API |
| STM32 PA2 (pin 16) | ESP32 GPIO44 / RXD0 (module pad 36) | USART2 TX → UART0 RX, 3.3 V |
| ESP32 GPIO43 / TXD0 (module pad 37) | STM32 PA3 (pin 17) | UART0 TX → USART2 RX, 3.3 V |
| STM32 GND | ESP32 GND | Shared logic reference; do not tie separate 3.3 V regulators |

The prototype relies on standard serial and peripheral buses to keep wiring manageable between boards. In the USB console setup, the Raspberry Pi communicates with the STM32 over USB CDC ACM, while the STM32 and ESP32-S3 exchange control messages over a 3.3 V UART link running at 115200 baud (8N1). Within PCB2, the ESP32-S3 writes DC setpoints to the MCP4725 DAC over I²C and programs the AD9833 waveform generator over a dedicated three-wire serial interface. On PCB3, the STM32 reads conversion results from the external ADC over SPI using a separate GPIO line to trigger each conversion. Exact pin assignments vary by board revision and are detailed in Chapter 6. [2, 3, 5]

During operation, the Raspberry Pi sends text-based console commands to the STM32 over USB CDC, and the STM32 coordinates with the ESP32-S3 over the 3.3 V UART link (115200 baud) using a lightweight handshake built around PING/PONG, MODE/ACK, SET, and STOP commands. On the host side, the Python USB logger parses incoming measurement lines and writes timestamped electrical data to a CSV file, while the separate motion service tracks estimated axis coordinates and scan events in a JSONL log. [5]

The motion and electrical STOP commands act on separate subsystems. To halt a test, stop the motor service and turn off the electrical stimulus. Check the physical probe position before restarting. [5]

## Test workflow

1.  Power OFF the stimulus outputs (STM32 0 command). Inspect the test point, DUT power state, common reference, pin polarity and maximum allowable stimulus.

2.  Select a test location from the PCB netlist or an operator-selected X/Y coordinate. For a manual setup, position the probes visually and check that the source probe cannot short adjacent pads.

3.  Reference the two X/Y stages to a physically verified safe origin. Keep both Y axes retracted to the clearance position before horizontal travel.

4.  Move X to the target, then approach with the Y axes. Verify contact at the intended nodes. The current setup has no integrated contact-force sensor.

5.  Select one generator mode (V, I, or A). The STM32 isolates the previously active measurement relays and directs the ESP32 to configure the selected output path.

6.  ESP32 programs MCP4725 DAC for DC voltage/current (or MCP4725 level + AD9833 for AC sine), enables the requested output relay group and reports acknowledgment/setpoint completion.

7.  After the handshake, the STM32 enables the selected relay and TMUX1204 path, reads conversions from the MCP33131, and calculates voltage, current, or AC RMS at the ADC.

8.  The Pi receives and logs timestamped MEASURE lines. Compare the result with a known-good PCB, a simulation, an expected value from the schematic, or an instrument reading.

9.  Send 0/STOP and confirm the stimulus is off before breaking probe contact or moving stages. Retract Y to safe clearance, move to next test point and repeat.

10.  After the final point, return stages to the software origin and export the measurement and motion histories. Re-reference after any lost steps, interrupted motion or power outage.

## Implemented limits

| Quantity | Implemented software behavior | Important limitation |
| --- | --- | --- |
| DC voltage | 0–9.000 V nominal setpoint | Calibrate and confirm measured output under load |
| DC current | 0–500.00 mA nominal setpoint | Test current limiting, MOSFET dissipation and load compliance |
| AC frequency | 100–50,000 Hz | Current firmware limit is 50 kHz (reduced from the initial 100 kHz design target) |
| AC level | 0–32 DAC control steps | Step is not a calibrated output current |
| ADC samples | 128 samples DC; 512 samples AC | ADC reference/gain and aliasing require verification |
| Motor limits | X 0–185 mm; Y 0–7.5 mm | Software limits only; no endstop feedback |
| Scan path | Five random X/Y targets and return | Software position estimate, not absolute sensor homing |

## Diagnostic scope

SPECTER evaluates a circuit node or path by injecting a known stimulus through the generation probe and reading the resulting response through the measurement probe. Commanding a setpoint does not by itself guarantee that the DUT received that exact level; the STM32 must measure the actual response and the operator must compare it against a known-good reference or schematic expectation. On a populated PCB, safe test limits also depend on component ratings, whether the board is powered, and whether surrounding circuitry can back-drive the stimulus output.

Current software scope: while the firmware handles stimulus control and electrical readback, automated netlist-driven fault isolation, defect classification, and thermal-camera fusion are not yet implemented. Interpreting a measurement as a specific fault therefore relies on comparing the logged data against a known-good baseline or adding higher-level diagnostic software in future work.

The prototype includes the STM32 and ESP32-S3 firmware, board interconnect documentation, USB console, Raspberry Pi CSV logger, and motion service. Thermal-camera processing, automatic probe-contact sensing, physical homing endstops, calibrated AC current readback, and autonomous netlist fault classification are outside the current build. The firmware provides the end-to-end control flow. Full bench testing is needed to quantify hardware accuracy.
