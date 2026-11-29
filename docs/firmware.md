# Embedded Firmware and Raspberry Pi Utilities

> Technical documentation derived from the final SPECTER capstone report (November 2026). Design values and command limits are not calibrated performance ratings.

## Subsystem responsibilities

| Software | Principal responsibility |
| --- | --- |
| STM32 firmware | Handles the USB console and generator handshake, selects relays and TMUX, acquires ADC readings and applies conversion/calibration. |
| ESP32-S3 firmware | Maps requested levels to DAC codes, programs AD9833, switches output relays and reports acknowledgment and status. |
| Pi USB logger | Sends accepted console commands, parses measurement lines and saves timestamped records to CSV. |
| Pi motion service | Maintains software coordinates, exchanges HTTP motion commands and logs waypoints. The companion runs in simulation by default. |

## Inter-controller wiring

| Origin | Destination | Signal / mode |
| --- | --- | --- |
| Pi USB-A | STM32 PCB USB-C | USB CDC ACM, 115200 baud serial API |
| STM32 PA2 (pin 16) | ESP32 GPIO44 / RXD0 (module pad 36) | USART2 TX → UART0 RX, 3.3 V |
| ESP32 GPIO43 / TXD0 (module pad 37) | STM32 PA3 (pin 17) | UART0 TX → USART2 RX, 3.3 V |
| STM32 GND | ESP32 GND | Shared logic reference; do not tie separate 3.3 V regulators |

## Console commands

| Pi / USB terminal command | Interpretation | Typical result |
| --- | --- | --- |
| p | Forward PING to ESP32 | PING SENT, then ESP32 PONG |
| v 5 | Request 5.000 V DC | MEASURE V \| Requested: ... \| Measured: ... |
| i 10 | Request 10 mA DC | MEASURE I ... |
| a 400 8 | AC 400 Hz, raw level step 8 | MEASURE A \| Frequency: ... \| ADC RMS: ... |
| 0 or s | STOP generator + measurement relay paths | STOP-related status |
| vzero | Capture voltage ADC zero after 0 V setup | Voltage zero calibration event |
| vcal 4.97 | Enter actual DMM voltage after setup | Voltage slope calibration event |
| vcal? | Read voltage calibration values | Status text |

## STM32–ESP32 protocol

The STM32 and ESP32-S3 communicate using a straightforward text handshake. In a typical voltage test, the STM32 sends STOP followed by MODE V, waits for ACK V from the ESP32, switches the measurement relay, and sends SET V 5000. The ESP32 replies with SETOK and then SETDONE V once the DAC ramp finishes, after which the STM32 streams periodic MEASURE V readings. During active tests, the STM32 sends KEEP V heartbeats and expects ALIVE V replies, while PING/PONG verifies basic UART connectivity. Full listings are provided in Appendices A and B.

## Source listings

| Appendix | Listing | Role |
| --- | --- | --- |
| A | STM32 measurement controller | Selected measurement firmware |
| B | ESP32-S3 signal generator | Matching generator firmware |
| C | Raspberry Pi USB serial and CSV logger | Companion USB serial and CSV logger |
| D | Raspberry Pi four-axis motion service | Companion four-axis motion service |

Four appendix listings can be uploaded separately under `firmware/`. These are report transcriptions, not the original build projects. Review pin maps and build configuration before flashing.

## Raspberry Pi motion service

Motion events are appended to ~/specter_motion_history.jsonl with UTC timestamps, event names, half-step counters, estimated positions, and job IDs. The service listens on HTTP port 8767 with endpoints GET /motion/status, GET /motion/history, and POST /motion/reference, /motion/move, /motion/run, /motion/reset, and /motion/stop. It starts in simulation mode by default and requires setting SPECTER_GPIO_CONFIRMED=YES to enable physical GPIO output.

Reference (/motion/reference) simply labels the stage's current physical position as software (0,0); it does not drive the axes toward a limit switch.

Reset (/motion/reset) commands the axes back to step count zero using internal counters. If steps were missed or motion was interrupted, this may not line up with the true physical origin.

Motor STOP (/motion/stop) halts the motion thread and turns off all stepper coil outputs, but it does not send an electrical STOP command to the STM32. Both subsystems must be stopped independently, backed by a physical power cutoff.

## Revision and integration caveats

The companion motion service assigns physical pins 12 and 33 to stepper coils by default. The bench harness uses those pins for the Z servos. Keep the motion service in simulation mode until its GPIO map matches the physical wiring. [5, 8]

Conversion formulas: the nominal ADC input voltage is calculated as V_ADC = ADC_mean × 4.096 / 65,536. For DC voltage, V_node = (V_ADC − V_zero) / k_V using default constants V_zero = 2.048 V and k_V = −0.200 V/V for the observed probe polarity. For DC current, the firmware computes I_mA = 1000 × (V_ADC − 2.5 V) / (0.050 Ω × 50).

For AC measurements, V_AC,RMS,ADC = RMS(ADC_code − mean_ADC_code) × 4.096 / 65,536, representing the RMS voltage at the ADC input rather than load current directly. The firmware times each capture to estimate the effective sampling rate and prints an ALIAS RISK warning whenever the sample rate drops below 10 × the requested AC frequency.

Voltage calibration is handled interactively over the console using vzero (at a verified 0 V input), vcal <actual DMM voltage> (at a stable reference voltage), vcal? to inspect active constants, and vreset to restore defaults. Because these calibration values are stored in RAM, they reset on power cycle unless saved externally.

The prototype includes the STM32 and ESP32-S3 firmware, board interconnect documentation, USB console, Raspberry Pi CSV logger, and motion service. Thermal-camera processing, automatic probe-contact sensing, physical homing endstops, calibrated AC current readback, and autonomous netlist fault classification are outside the current build. The firmware provides the end-to-end control flow. Full bench testing is needed to quantify hardware accuracy.
