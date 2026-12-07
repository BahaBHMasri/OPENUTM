# Open UTM

A student-built universal testing machine for polymers and selected composites. The frame and drive have a 20 kN design target. The verified operating range is pending mechanical testing and force calibration.

### AI DISCLOSURE

ChatGPT and Codex were used to help write and revise firmware and documentation, including the bench operation guide and the PCB serviceability plan. Our team is responsible for the design decisions and for verifying how the machine performs on the bench.

## Start here

- [Bench operation guide](docs/operation.md) — check live readings, record a bench run and export the data.
- [PCB serviceability plan](hardware/modules.md) — proposed replaceable modules and their interfaces.

## Source layout

| Folder | Purpose |
| --- | --- |
| firmware/controller | ESP32-S3 controller, sensor acquisition, test logging and browser console |
| firmware/controller/web | Editable HTML, CSS and JavaScript for the console |
| firmware/nano_motor | Arduino Nano motor pulse generation and serial link |
| firmware/camera and firmware/camera2 | ESP32-CAM sketches and settings for each camera |
| firmware/tools | Run `python3 firmware/tools/embed_web.py` from the repository root after editing the console. This rebuilds the header compiled into the controller. |

This first snapshot collects development sources. Matching board-package versions, upload settings and an integrated hardware check are still needed for a reproducible firmware release. The controller currently creates an open Wi-Fi access point for bench development. The team still needs to choose reuse licenses for the firmware, hardware design files and documentation.

### AI DISCLOSURE

ChatGPT and Codex were used to help write and revise firmware and documentation, including the bench operation guide and the PCB serviceability plan. Our team is responsible for the design decisions and for verifying how the machine performs on the bench.
