# PCB2 — Programmable Signal Generator

> Technical documentation derived from the final SPECTER capstone report (November 2026). Design values and command limits are not calibrated performance ratings.

## Board overview

![PCB2](../pcb2-generator.png)

On the Generator PCB (PCB2), the ESP32-S3 acts on mode and level commands received from the STM32. For DC excitation, it drives an MCP4725 12-bit DAC to establish the analog setpoint; for AC excitation, it programs an AD9833 direct digital synthesizer (DDS) to produce the sine wave while using the DAC to scale the output amplitude. A ULN2003 driver energizes a bank of output relays so that only the active signal path is connected to the shared generation probe terminal. Pin mappings between the firmware and the populated board are tied to the specific PCB revision. [2, 5]

On PCB2, J1 supplies 5 V to the relays and J2 carries UART to the STM32. J4 brings in the ±12 V analog rails. J5 connects the generation probe and its ground return. The firmware setpoint is the requested value. The actual voltage or current at the DUT depends on the output stage gain, rail headroom, load impedance, and calibration. [2, 5]

## Stimulus modes

| Mode | Signal path | Main components |
| --- | --- | --- |
| DC voltage | DAC setpoint through the precision output amplifier to the shared probe | MCP4725, OPA197, K1 |
| DC current | DAC setpoint into a feedback loop that regulates current through a power transistor | OPA197, INA180, IRF4905, K2 |
| AC | DDS waveform scaled by a multiplier and driven by a power amplifier | AD9833, AD633, LT1210, K3 |

## Firmware GPIO mapping

| Firmware GPIO | WROOM-1 pad | Connection |
| --- | --- | --- |
| GPIO5 | 5 | AC relay driver group |
| GPIO6 | 6 | DC current relay driver group |
| GPIO7 | 7 | Voltage relay driver group |
| GPIO8 | 12 | MCP4725 SDA |
| GPIO9 | 17 | MCP4725 SCL |
| GPIO11 | 19 | AD9833 DATA (software serial) |
| GPIO12 | 20 | AD9833 SCLK |
| GPIO13 | 21 | AD9833 FSYNC |
| GPIO18 | 11 | User STOP button active low |
| GPIO44 / RXD0 | 36 | UART0 RX from STM32 PA2 |
| GPIO43 / TXD0 | 37 | UART0 TX to STM32 PA3 |
| GPIO19 | 13 | Native USB D- (when used) |
| GPIO20 | 14 | Native USB D+ (when used) |
| GPIO0 | 27 | ROM boot selection / strapping (board dependent) |
| EN | 3 | Module enable/reset |
| 3V3 | 2 | 3.3 V supply |
| GND | 1,40,41 | Ground including thermal pad |

The pad numbers in Table 16 correspond to the bare ESP32-S3-WROOM-1/1U module footprint rather than a generic development board header. Always confirm the exact module variant and PCB footprint before probing individual pads.

In the current generator firmware, GPIO18 is assigned to the active-low emergency STOP button; verify this assignment against the populated board revision before testing.

## Transfer functions and waveform generation

DC voltage mode: the ESP32-S3 takes a nominal millivolt target, converts it into a 12-bit MCP4725 DAC code, ramps the output smoothly in small steps, and closes the voltage output relay. The firmware assumes a nominal stage gain of Vout ≈ 2.8 × VDAC (with a 3.3 V DAC reference), so the actual gain should be calibrated on the assembled analog output stage.

DC current mode: the requested microampere target is converted to a DAC code using the nominal current-control transfer function. Although the firmware accepts setpoints up to 500 mA, actual compliance depends on load resistance and power-transistor dissipation; MOSFET safe operating area, heatsinking, and short-circuit protection must be verified on the bench independently of software limits.

AC mode: the AD9833 frequency tuning word is computed as round(f_out × 2^28 / 25,000,000) assuming a 25 MHz reference clock. Sine amplitude is scaled via the MCP4725 DAC across 0–32 raw control steps (which are control steps rather than calibrated milliampere values), and the firmware permits frequencies from 100 Hz to 50,000 Hz.

## Command limits

| Quantity | Implemented software behavior | Important limitation |
| --- | --- | --- |
| DC voltage | 0–9.000 V nominal setpoint | Calibrate and confirm measured output under load |
| DC current | 0–500.00 mA nominal setpoint | Test current limiting, MOSFET dissipation and load compliance |
| AC frequency | 100–50,000 Hz | Current firmware limit is 50 kHz (reduced from the initial 100 kHz design target) |
| AC level | 0–32 DAC control steps | Step is not a calibrated output current |
| ADC samples | 128 samples DC; 512 samples AC | ADC reference/gain and aliasing require verification |
| Motor limits | X 0–185 mm; Y 0–7.5 mm | Software limits only; no endstop feedback |
| Scan path | Five random X/Y targets and return | Software position estimate, not absolute sensor homing |

## Verification and safety

1.  For DC current, start at a low setting such as i 10 into a suitable known load. Measure actual current using a trusted instrument or series shunt and observe component temperature.

2.  Do not begin at 500 mA. Increase in controlled steps only after validating load compliance, analog current regulation, current limiting and MOSFET heat dissipation.

3.  For AC, select 100–400 Hz at a low raw level, such as a 400 1. Use an oscilloscope to check the sine-wave frequency and amplitude across an appropriate dummy load.

4.  Test representative higher frequencies only after verifying waveform integrity and analog bandwidth. Compare measured frequency and RMS voltage against calibrated instruments; AC step is not current in mA.
