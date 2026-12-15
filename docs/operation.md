# Bench operation guide

This procedure checks the measurement and recording system with the motor drive supply isolated and no specimen under load. Loaded operation needs its own validated procedure and operating range.

1. Power up with the fixture unloaded. The S3 waits two seconds, then starts the UTM network and retries failed starts after two seconds. Join UTM and open http://192.168.4.1. See /status for startup attempts and reset reason, or use serial at 115200 baud if the network stays unavailable.
2. Check the live preview and choose the installed **Load cell** under Test. Use the label on the actual sensor. A unique match across 20 stable samples enables a preview using the saved unloaded baseline. Preview alone cannot start motion. Enter a recognizable test name. For an image run, confirm the intended camera is online and ready, then enable capture. For a measurement-only run, leave capture unchecked.
3. Check the selected cell, remove any specimen preload and select **Start test**. Keep the fixture still through camera preparation and automatic zeroing. Wait for **Test running**. Move the loose scale and watch the displacement change during the run. Select **Stop test**. If the controller rejects the start, record the message and check the indicated device before retrying.
4. Choose **Download data CSV**. Open the file and verify it contains multiple samples, advancing times and the displacement change you observed. If cameras participated, choose **Download images** and verify each expected camera produced images. Keep the CSV and images together. Open the CSV in the [results viewer](../results-viewer/README.md) to review the test or export a PDF report.

## Lab profiles

The included profiles apply to the two original cells and their HX711 setup. With the drive isolated, check unloaded readings, verify each cell at independent known loads and check that choosing the other cell is rejected. A new sensor of the same capacity needs its own profile.

| Cell | Counts/N | Saved zero | Original reading x in N | Fitted force in N |
|---|---:|---:|---:|---:|
| 100 kg | −4564.419722 | −1182419 | 204.2–980 | 1.0321933743 x − 4.6995479 |
| 1000 kg | −402.026516 | 16800 | 329.3–9086 | 1.1366737713 x − 44.2761875 |

The original reading is the magnitude of net counts divided by the reference factor. The controller keeps the original conversion through the 1.5 kg reference (14.71 N), then linearly interpolates to the first fitted point. This low-force region is an estimate. Above the last point the line extrapolates. The lab data came from compression. Verify tension separately. No 20 N adjustment is applied.

## Adding or replacing profiles

In **Developer Options → Manage load cells**, select the installed cell or add a profile. The controller provides eight slots, including both lab profiles. Existing saved custom calibrations take precedence. Using **Calibrate** replaces the selected fit with a single-reference factor. Skip these steps for the original lab profiles. Set a distinct name, rated capacity in kg and a software force limit in N. Starter limits equal the nominal capacity converted to newtons. Reduce them for the fixture, machine and stopping margin before use.

1. With the fixture installed and no specimen load, select **Tare unloaded** and wait for completion.
2. Apply a known reference mass within the configured limit. Hold it steady, enter the mass in kg, check the date and select **Calibrate**. Wait for confirmation that the controller saved the calibration.
3. Remove the reference and check the zero. Verify readings at independent known loads over the intended range. Repeat for each cell. Changing the rated capacity clears the calibration.
4. Restart the controller and reselect the cell. Check the saved date, factor and force limit. Selection and tare are cleared on reboot. Profile changes also clear the tare.

The controller stores a signed counts-per-newton factor and unloaded baseline per profile in flash. A difference above 200,000 raw counts blocks selection and starting. This check assumes an unloaded fixture and cannot identify a sensor with certainty. Always verify the physical label. Fixture weight, preload and sensor changes can shift the reading.

Each start takes 20 fresh samples after any camera reference capture, typically about two seconds. Zeroing subtracts any existing load, including specimen preload. A spread above 500 counts, a shift above 500 counts during preparation, invalid readings or a five-second collection timeout prevent motion. These bench thresholds need verification with the installed fixtures. Check cancellation with **Stop test** during zeroing before connecting the drive supply.

During a run, a measured net force at or above the profile limit, invalid ADC data or a signal gap over 500 ms requests a motor stop. Sampling delays and stopping travel can allow overshoot. Keep independent overload and emergency protection in place. The measurement CSV and PDF use the profile recorded at test start.
