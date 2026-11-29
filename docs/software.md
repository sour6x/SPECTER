# Desktop Application and Gerber Analysis

> Technical documentation derived from the final SPECTER capstone report (November 2026). Design values and command limits are not calibrated performance ratings.

## Offline demonstration

![Software PCB viewer](../software-pcb-viewer.png)

The screenshots in this section come from an offline run of the SPECTER desktop app using the SCBiS Measurement PCB design files. The run covered file import, board viewing and design checks. The prototype stayed disconnected. [12]

The PCB Analysis page shows the nine Gerber files, the plated and non-plated drill files, the KiCad XML netlist, and the IPC-D-356 file. The app reported a board size of 110.050 × 90.050 mm, along with 229 drill objects, 137 nets, and 11 test points. It also reported that the IPC coordinates aligned with the Gerber data.

## Board viewer

After import, the PCB Viewer shows the board outline, top copper, component labels and test points. The layer controls switch the view between the two copper sides. The coordinate readout helps locate a pad before positioning the probes.

## Design checks

Fault Analysis listed Gerber objects that it could not match to a netlist coordinate. The file origins and net assignments should be checked for those objects. The screens also disagreed on the drill count. PCB Analysis reported 229 drill objects, while the drill tiles in Fault Analysis and Reports showed zero. The cause has yet to be verified.

## Test planning

The Testing page showed 11 test points in the imported model. The survey proposed no test steps for this file set, and the run status remained “Not Run.” The planner’s coordinates need to be checked before the app can build a test sequence.

## Reporting

The Reports page lists each design finding with its source layer, coordinates, and a suggested check. The app can export a text report or save the findings as a CSV file. The preview shows the design checks.

## Arm and measurement controls

The Robotic Arm page has controls for the Pi connection, arm movement, and the STM32 USB console. From the console, the operator can set the requested stimulus, ping the generator, or stop the electrical output. The Pi, STM32, and arm were disconnected when we took the screenshot, and we did not send a test command. [12]

## Scope

The demonstrated desktop application was offline. No hardware-connected automated test sequence or fault classification was validated in the report.
