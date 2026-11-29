# PCB1 — Power Distribution

> Technical documentation derived from the final SPECTER capstone report (November 2026). Design values and command limits are not calibrated performance ratings.

## Board overview

![PCB1](../pcb1-power.png)

Power PCB

The Power PCB (PCB1) takes a nominal 24 V DC input at connector J1 and passes it through a fuse and reverse-polarity protection stage before feeding the onboard buck and inverting regulators. Each regulator stage uses its own inductor, filtering capacitors, and feedback divider to generate the individual logic, analog, and motor rails listed in Table 4. Onboard LEDs give a quick visual check that each rail is up, though actual rail voltages should always be measured at the load connectors during bring-up. [1]

U1 (XL4016E1) supplies the adjustable motor rail. Three AP64500 buck converters, U2, U3, and U4, supply the 5.1 V Raspberry Pi rail, the 5 V signal and relay rail, and the +12 V branch, respectively. U5 (TPS54360B) generates the −12 V analog rail. In the separate motor bench tests, a 12 V-to-5 V buck converter powered the ULN2003 driver perfboard. The Raspberry Pi and motor drivers shared ground, with separate positive supply rails. [1, 4]

## Connector and rail map

| Connector | Rail | Design role |
| --- | --- | --- |
| J1 | 24 V input | External supply input and return |
| J2 | 5.1 V | Raspberry Pi supply branch |
| J3 | Adjustable motor rail | Auxiliary and motor supply branch |
| J4 | +12 V | Feeds the Measurement PCB |
| J5 | 5 V | Generator signal and relay supply |
| J6 | -12 V, GND, +12 V | Bipolar supply for Generator analog stages |

## Bench verification

Verify input polarity and each rail at the load connector, initially with downstream boards disconnected. Check under representative load and record input current and heating. LEDs indicate rail presence, not voltage accuracy. The motor bench harness used a separate 12 V-to-5 V buck converter.

## Integration

See [system architecture](architecture.md) and [commissioning](validation.md).
