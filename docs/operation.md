# Bench operation guide

This procedure checks the measurement and recording system with the motor drive supply isolated and no specimen under load. Loaded operation needs its own validated procedure and operating range.

1. With power off, connect the controller, displacement scale (DRO), HX711 and the intended load cell. If capturing images, fit the camera microSD cards. Keep motor drive power isolated throughout this check.
2. Power the control electronics, join the controller’s UTM Wi-Fi network and open http://192.168.4.1 in a browser.
3. Move the loose DRO scale a small measured distance. Compare the sign and magnitude on the console with the scale display. Record which load cell is fitted. An **Uncalibrated** indication means a force value in newtons is unavailable. Use the matching calibration before recording force measurements.
4. Enter a recognizable test name if prompted. For an image run, confirm the intended camera is online and ready, then enable capture. For a measurement-only run, leave capture unchecked.
5. Select **Start test**. Move the loose scale and watch the displacement change during the run. Select **Stop test**. If the controller rejects the start, record the message and check the indicated device before retrying.
6. Choose **Download data CSV**. Open the file and verify it contains multiple samples, advancing times and the displacement change you observed. If cameras participated, choose **Download images** and verify each expected camera produced images. Keep the CSV and images together.
7. Record the firmware revision, installed sensor, calibration identifier and any missing readings alongside the files.

## Before issuing a loaded-test manual

Fill in the verified working load and travel for each fixture, the approved installation and alignment procedure, force calibration references and accepted error, pre-run limit and emergency-stop checks, unloading and specimen removal, and recovery after a fault or power loss. Validate these steps on the assembled machine and identify the hardware and firmware revisions covered.
