# Bench operation guide

This procedure checks the measurement and recording system with the motor drive supply isolated and no specimen under load. Loaded operation needs its own validated procedure and operating range.

1. Power the machine, join the controller’s UTM Wi-Fi network and open http://192.168.4.1 in a browser. If the controller's network does not show, keep power on and press the reset button on the interface
2. Enter a recognizable test name. For an image run, confirm the intended camera is online and ready, then enable capture. For a measurement-only run, leave capture unchecked.
3. Select **Start test**. Move the loose scale and watch the displacement change during the run. Select **Stop test**. If the controller rejects the start, record the message and check the indicated device before retrying.
4. Choose **Download data CSV**. Open the file and verify it contains multiple samples, advancing times and the displacement change you observed. If cameras participated, choose **Download images** and verify each expected camera produced images. Keep the CSV and images together. Open the CSV in the [results viewer](../results-viewer/README.md) to review the test or export a PDF report.
