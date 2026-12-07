# Replaceable PCB modules — proposed design

Service condition: machine unloaded, motion secured and all supplies isolated, including USB. The proposed connectors support replacement with power removed. Powered insertion would require a separate electrical design and validation.

| Service item | Proposed mounting or connector | Check after replacement |
| --- | --- | --- |
| ESP32-S3 and Arduino Nano | Socketed headers with board outline, orientation mark and mechanical support | Board identity, firmware revision and UART link |
| HX711 | Removable module with keyed connector or polarized carrier | Supply and logic levels, zero and calibration with the installed load cell |
| Load cell | Separate keyed sensor plug labeled E+, E−, A+, A− and shield where used | Sensor ID, capacity, polarity and matching calibration |
| DRO | Keyed plug labeled supply if used, ground, clock and data | Reading direction and agreement with the scale |
| Camera 1 and 2 | Labeled removable harness per camera with power, ground and trigger | Camera identity, trigger and saved image |
| Motor drivers | Individually mounted drivers with detachable control wiring and rated power connectors | Current and microstep settings, direction and synchronized travel during commissioning |

Choose actual connector part numbers after confirming current, wire size, voltage and mating orientation. Record pin 1 and connector views in the schematic. Use incompatible plugs where a mistaken connection could put motor power onto a sensor input. PCB layout, connector selections and replacement tests are pending.
