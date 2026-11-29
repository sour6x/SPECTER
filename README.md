
# SPECTER

**Smart Probe for Electronic Circuit Testing, Evaluation and Routing**

A semi-automated PCB testing and diagnostic platform integrating custom mixed-signal electronics, programmable electrical excitation, dual-probe robotics and Gerber-based PCB analysis.

![Status: Prototype](https://img.shields.io/badge/Status-Prototype-orange) ![STM32](https://img.shields.io/badge/STM32-F446-blue) ![ESP32](https://img.shields.io/badge/ESP32-S3-red) ![Raspberry Pi](https://img.shields.io/badge/Raspberry%20Pi-4B-C51A4A)

<p align="center">
  <img src="pics/specter-prototype.png" alt="Final assembled SPECTER prototype" width="460">
</p>
<p align="center"><em>Assembled SPECTER prototype with dual probe stages and electronics enclosure.</em></p>

## 1. Project overview

Diagnosing faults on a populated printed circuit board often requires repeated manual probing, adjustment of bench instruments and comparison of measured signals. SPECTER brings these operations into a single modular benchtop platform. One movable probe applies a programmable electrical stimulus, while a second probe measures the response at a selected test point. Measurements can then be compared with expected circuit behavior or a known-good board.

The project was developed as a final-year B.Tech Electronics and Communication Engineering capstone at VIT-AP University, November 2026.

### Project objectives

- Integrate programmable DC voltage, DC current and AC excitation with electrical response acquisition.
- Design and fabricate dedicated power, generation and measurement PCBs.
- Position independent generation and measurement probes at selected PCB test points.
- Support Gerber and netlist analysis, test-point visualization and engineering reports.
- Establish a foundation for systematic, non-destructive PCB fault investigation.

## 2. System architecture

<p align="center"><img src="pics/system-architecture.png" alt="SPECTER system block diagram" width="850"></p>

The Raspberry Pi 4B acts as the supervisory controller. It communicates with the STM32F446 on the Measurement PCB through USB CDC. The STM32 communicates with the ESP32-S3 on the Generator PCB using a 3.3 V UART link at 115200 baud.

| Subsystem | Function |
| --- | --- |
| PCB1 — Power | Regulated logic, analog and motor supply rails |
| PCB2 — Generator | Programmable DC voltage, DC current and AC excitation |
| PCB3 — Measurement (SCBiS) | Analog conditioning, channel selection and 16-bit data acquisition |
| Raspberry Pi 4B | System coordination, serial commands, logging and motion control |
| Dual-probe robotic stage | Independently positions the stimulus and measurement probes |
| Desktop application | PCB file analysis, visualization, test planning and reporting |

## 3. Custom PCB hardware

<p align="center"><img src="pics/fabricated-pcbs.jpg" alt="Three fabricated SPECTER PCBs" width="850"></p>
<p align="center"><em>Fabricated boards, left to right: Power PCB, Measurement PCB and Generator PCB.</em></p>

### PCB1 — Power Distribution

<p align="center"><img src="pics/pcb1-power.png" alt="Power PCB 3D render" width="600"></p>

PCB1 distributes power from a nominal 24 V DC bench supply to the analog, digital and mechanical subsystems. The board incorporates input fusing, reverse-polarity protection and dedicated switching regulators.

| Feature | Implementation |
| --- | --- |
| Input | 24 V DC nominal |
| Raspberry Pi supply | 5.1 V |
| Generator logic and relays | 5 V |
| Analog supply | +12 V and −12 V |
| Measurement PCB supply | +12 V |
| Motor and auxiliary supply | Adjustable rail |
| Regulators | AP64500, XL4016E1 and TPS54360B |

[Detailed PCB1 Technical Documentation](docs/pcb1-power.md)

### PCB2 — Programmable Signal Generator

<p align="center"><img src="pics/pcb2-generator.png" alt="Signal Generator PCB 3D render" width="600"></p>

PCB2 produces the test stimulus under ESP32-S3 control. The MCP4725 12-bit DAC establishes DC setpoints, while the AD9833 direct digital synthesizer provides AC excitation. A ULN2003 relay driver selects the active output path to the generation probe.

| Mode | Design implementation | Firmware command range |
| --- | --- | --- |
| DC voltage | MCP4725 DAC and OPA197 output amplifier | 0–9 V nominal |
| DC current | OPA197, INA180 current feedback and IRF4905 power transistor | 0–500 mA nominal |
| AC excitation | AD9833 DDS, AD633 multiplier and LT1210 amplifier | 100 Hz–50 kHz |

These values describe the implemented software limits, not independently calibrated electrical performance. Actual outputs depend on load impedance, rail headroom and calibration.

[Detailed PCB2 Technical Documentation](docs/pcb2-generator.md)

### PCB3 — Measurement and Data Acquisition (SCBiS)

<p align="center"><img src="pics/pcb3-measurement.png" alt="SCBiS Measurement PCB 3D render" width="600"></p>

PCB3 captures the electrical response from the measurement probe. Its relay-selected analog front ends condition the incoming signal before multiplexing, buffering, filtering and digitization. The STM32F446 controls measurement modes, acquires ADC samples over SPI and communicates with the host and generator.

| Feature | Implementation |
| --- | --- |
| Controller | STM32F446RET6 |
| DC voltage branch | Differential measurement, scaling and midpoint bias |
| DC current branch | 50 mΩ shunt and INA240A2 current-sense amplifier |
| AC response branch | OPA320 current-to-voltage conditioning stage |
| Analog multiplexer | TMUX1204 |
| ADC | MCP33131-10, 16-bit SAR |
| Voltage reference | REF5040, nominal 4.096 V |
| Anti-aliasing network | 33 Ω series resistor and 2.2 nF capacitor |
| Input power protection | MAX17608 |
| Interfaces | SPI, UART, USB CDC and SWD |

The signal chain is designed to support different electrical measurement modes through a shared ADC. The conversion factors, current-sense reference offset and AC transfer function must be verified during calibration.

[Detailed PCB3 Technical Documentation](docs/pcb3-measurement.md)

## 4. Dual-probe robotic positioning

<p align="center"><img src="pics/robot-cad.png" alt="CAD model of the dual probe robotic assembly" width="700"></p>

The mechanical system consists of two independently movable probe heads: one for stimulus generation and one for measurement. Each head has an X and Y stage driven by geared stepper motors and a servo-actuated vertical slider for spring-loaded probe contact.

- Four belt-driven horizontal axes and two SG90 servo-driven Z axes.
- GT2 belts and 20-tooth pulleys for horizontal motion.
- 3D-printed gantry, probe holders, support structures and electronics enclosure.
- Overhead camera mount for future camera-to-probe registration.
- Open-loop position tracking from a manually established origin.

The current prototype does not have encoder feedback or automatic endstop homing. Positioning accuracy and repeatability remain to be characterized.

[Detailed Robotics Documentation](docs/robotics.md)

## 5. Embedded firmware and host control

| Platform | Responsibility |
| --- | --- |
| ESP32-S3 | DAC setpoints, DDS frequency control, relay switching and generator status |
| STM32F446 | Measurement mode selection, analog multiplexer control, ADC sampling and communication |
| Raspberry Pi 4B | USB serial commands, timestamped CSV logging, motion services and probe movement |

The controllers exchange commands including `PING/PONG`, `MODE/ACK`, `SET` and `STOP`. The Raspberry Pi companion motion service includes a simulation mode. GPIO assignments must be checked against the actual wiring before enabling live motion.

[Detailed Firmware Documentation](docs/firmware.md)

## 6. Desktop application and Gerber analysis

<p align="center"><img src="pics/software-pcb-viewer.png" alt="SPECTER desktop application showing the PCB viewer" width="850"></p>

The desktop application provides an operator interface for PCB design inspection and test planning. Its offline demonstration used the SCBiS Measurement PCB design files.

- Gerber, plated/non-plated drill, KiCad XML netlist and IPC-D-356 import.
- Interactive PCB viewer with copper layers, component labels and test points.
- Design consistency checks and identification of unmapped Gerber geometry.
- Test-planning workspace and engineering report export.
- Robot movement and STM32 console control interfaces.

The offline demonstration identified 137 nets and 11 test points. The hardware was disconnected during this demonstration; automatic test sequence execution and live camera registration have not yet been validated.

[Detailed Software Documentation](docs/software.md)

## 7. Intended test workflow

1. Import and inspect the board design files, then identify the target test points.
2. Establish the probe coordinate reference and confirm the selected pad positions.
3. Keep the electrical stimulus disabled while moving both probe heads.
4. Lower the probes onto the selected pads and enable the requested DC or AC excitation.
5. Acquire the response through PCB3 and log the measurement on the Raspberry Pi.
6. Compare the response with the expected circuit behavior or a known-good board.
7. Disable the stimulus, lift the probes and repeat at the next test point.

Potential diagnostic applications include investigation of open traces, solder bridges, abnormal bias or current draw, and frequency-dependent circuit responses. These applications require controlled fault-fixture validation.

## 8. Prototype status and future work

**Completed and demonstrated:**

- Three fabricated and populated custom PCBs.
- Assembled dual-probe mechanical prototype and electronics enclosure.
- Initial STM32–ESP32-S3 PING/PONG communication check.
- Loaded generation-axis stepper operation at 50 full steps/s in bench testing.
- Offline Gerber and netlist import, visualization and design checks.

**Next development steps:**

- Multi-point voltage and current calibration against independent instruments.
- AC response and bandwidth characterization.
- Probe positioning repeatability and clearance verification.
- Camera-to-Gerber alignment and probe registration.
- Known-good board and controlled fault-fixture testing.
- Automated fault classification after validation.

## 9. Technical documentation

Detailed engineering documentation is available in the [docs](docs/) directory.

| Document | Description |
| --- | --- |
| [System Architecture](docs/architecture.md) | System design, subsystem interfaces and operating methodology |
| [PCB1 — Power Distribution](docs/pcb1-power.md) | Power architecture, voltage regulators and connector specifications |
| [PCB2 — Signal Generator](docs/pcb2-generator.md) | Programmable excitation, DAC, DDS and output circuitry |
| [PCB3 — Measurement](docs/pcb3-measurement.md) | Analog front-end design, ADC, measurement circuitry and calibration |
| [Robotics](docs/robotics.md) | Mechanical design, motor interfaces and probe positioning |
| [Embedded Firmware](docs/firmware.md) | Controller firmware, communication protocols and commands |
| [Desktop Software](docs/software.md) | Gerber analysis, PCB visualization and operator interface |
| [Testing and Validation](docs/validation.md) | Commissioning procedures, calibration and experimental observations |
| [References](docs/references.md) | Technical references and supporting documentation |

## 10. Repository structure

```
SPECTER/
├── docs/
│   ├── README.md
│   ├── architecture.md
│   ├── pcb1-power.md
│   ├── pcb2-generator.md
│   ├── pcb3-measurement.md
│   ├── robotics.md
│   ├── firmware.md
│   ├── software.md
│   ├── validation.md
│   └── references.md
├── pics/
│   ├── specter-prototype.png
│   ├── system-architecture.png
│   ├── fabricated-pcbs.jpg
│   ├── pcb1-power.png
│   ├── pcb2-generator.png
│   ├── pcb3-measurement.png
│   ├── robot-cad.png
│   └── software-pcb-viewer.png
├── LICENSE
└── README.md
```

## 11. Team

- Sidharth P
- Vyshnav Harilal
- V Raj Narayanan
