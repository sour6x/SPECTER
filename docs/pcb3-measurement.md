# PCB3 — Measurement (SCBiS)

> Technical documentation derived from the final SPECTER capstone report (November 2026). Design values and command limits are not calibrated performance ratings.

## Board overview

![PCB3](../pcb3-measurement.png)

On the SCBiS Measurement PCB (PCB3), GEN_SENSE_A connects to J7 pin 1 and o_p_probe connects to J6 pin 1. Pin 2 on both headers connects to ground. The STM32 selects a measurement branch using relays K1, K2, and K3. The ULN2003 driver (U2) sinks the relay coil current. [3, 6]

U3 (TMUX1204) selects the conditioned voltage for the ADC. That voltage passes through the R63/R9 scaling network, the U11 unity-gain buffer, and the anti-aliasing filter at the ADC input. The filter uses R1 (33 Ω) and C10 (2.2 nF). The MCP33131-10 (U1) sends 16-bit samples to the STM32 over SPI. Probe current stays in the selected input branch. U3 switches only the conditioned voltage. [3, 6]

PCB3 receives raw +12 V at J4 pin 2, with ground on pin 1. The MAX17608 input protection switch (U27) feeds PS1 and U22, which supply the +5 V and +3.3 V rails. U20 supplies +1.8 V to the ADC analog core, and the REF5040 sets the nominal ADC full-scale range to 4.096 V. J1 provides the SWD debug connection, J2 connects to the Generator PCB UART, and J3 provides an alternate Raspberry Pi UART connection. The USB console uses the STM32 USB-C port at J8. [3, 5, 6]

## Analog front-end branches

| Branch | Input and conditioning | TMUX1204 input |
| --- | --- | --- |
| DC voltage | K1 closes the J7 path. U4 compares J7 and J6, scales their difference and adds VMID. | S1 |
| DC current | K2 and F2 route J6 to the 50 mΩ U17 shunt. U6 (INA240A2) amplifies the shunt voltage. | S2 |
| AC response | J6 through K3 and F3 to U10 (OPA320). Its feedback network converts current to a voltage around VMID. | S3 |
| Reference level | U26 buffers half the 4.096 V reference to produce nominal 2.048 V VMID. | S4 |

## Scaling and revision differences

| Item | Layout or source behavior | Interpretation |
| --- | --- | --- |
| Voltage scale | U4 has a nominal gain magnitude of 0.2 V/V. The shared R63/R9 network adds attenuation. | The firmware uses a nominal negative slope for its probe orientation. Establish actual polarity and slope with a DMM. |
| DC current zero | The STM32 code subtracts 2.5 V, whereas the latest layout ties both INA240 reference pins to GND. | Those configurations differ. Measure the actual zero and verify conversion against a known current before reporting current values. |
| AC reading | The firmware reports the RMS voltage of the AC component at the ADC input. | Turning an ADC voltage into load current requires a verified transfer function and suitable bandwidth. |
| Reference and supply | REF5040 provides nominal 4.096 V. The ADC uses local 1.8 V analog and 3.3 V I/O rails. | Check voltages on the actual assembly before attributing an anomalous reading to software. |

As a quick sanity check on the DC current branch, a 100 mA load through the nominal 0.050 Ω shunt produces a 5 mV drop, which the INA240A2 (50 V/V nominal gain) amplifies to 0.250 V above its reference pin before entering the shared ADC path. Because actual shunt tolerances and reference offsets affect the final reading, the reference voltage, polarity, known test current, and raw ADC output should all be logged together during bench calibration. [6, 7]

## STM32 pin map

| STM32 signal | Physical IC pin | Connected function / role |
| --- | --- | --- |
| PA2 | 16 | USART2 TX to ESP32 RX |
| PA3 | 17 | USART2 RX from ESP32 TX |
| PC10 | 51 | Unused in the USB demonstration |
| PC11 | 52 | Unused in the USB demonstration |
| PB0 | 26 | Voltage measurement relay control |
| PB1 | 27 | DC current measurement relay control |
| PB2 | 28 | AC measurement relay; BOOT1 alternate function |
| PB3 | 55 | TMUX1204 A0 select |
| PB4 | 56 | TMUX1204 A1 select |
| PB5 | 57 | TMUX1204 enable |
| PA5 | 21 | SPI1 SCK ADC clock |
| PA6 | 22 | SPI1 MISO ADC data |
| PA7 | 23 | SPI1 MOSI configured (not primary ADC command input) |
| PA8 | 41 | ADC conversion trigger CNV |
| PA11 | 44 | USB FS D- / board USB-C data |
| PA12 | 45 | USB FS D+ / board USB-C data |
| PA13 | 46 | SWDIO debug/programming |
| PA14 | 49 | SWCLK debug/programming |
| NRST | 7 | Hardware reset |
| BOOT0 | 60 | ROM boot selection input |
| VDD | 19,32,48,64 | Digital supply pins, 3.3 V |
| VSS | 18,31,47,63 | Digital ground pins |
| VDDA/VREF+ | 13 | Analog supply/reference pin |
| VSSA/VREF- | 12 | Analog ground/reference pin |

Boot and flashing notes: during normal operation, the STM32 enumerates as a USB CDC device, whereas the built-in ROM DFU bootloader enumerates separately (typically VID:PID 0483:DF11) when the boot pins and reset sequence are configured accordingly. Because PB2 is shared with BOOT1, avoid driving it into an unexpected state during power-up. Boot behavior also depends on option bytes and BOOT0/BOOT1 strapping; the SWD header (J1) remains available as a direct programming and debugging interface.

## ADC conversion and calibration

External ADC acquisition: the STM32 samples the 16-bit MCP33131-10 over SPI1 using PA8 as the conversion-start trigger, with a nominal 4.096 V full-scale reference from the REF5040. Each DC reading averages 128 samples, while AC mode captures 512 samples and subtracts the mean to compute the AC RMS component.

Conversion formulas: the nominal ADC input voltage is calculated as V_ADC = ADC_mean × 4.096 / 65,536. For DC voltage, V_node = (V_ADC − V_zero) / k_V using default constants V_zero = 2.048 V and k_V = −0.200 V/V for the observed probe polarity. For DC current, the firmware computes I_mA = 1000 × (V_ADC − 2.5 V) / (0.050 Ω × 50).

For AC measurements, V_AC,RMS,ADC = RMS(ADC_code − mean_ADC_code) × 4.096 / 65,536, representing the RMS voltage at the ADC input rather than load current directly. The firmware times each capture to estimate the effective sampling rate and prints an ALIAS RISK warning whenever the sample rate drops below 10 × the requested AC frequency.

Voltage calibration is handled interactively over the console using vzero (at a verified 0 V input), vcal <actual DMM voltage> (at a stable reference voltage), vcal? to inspect active constants, and vreset to restore defaults. Because these calibration values are stored in RAM, they reset on power cycle unless saved externally.

## Calibration caution

The layout and firmware current-reference assumptions differ. Verify actual offset and transfer function against a known current before using converted values. The AC reading is ADC-input RMS voltage, not a calibrated load-current value.
