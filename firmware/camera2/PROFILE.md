# Camera 2 image profile

Camera 2 only: UXGA 1600×1200, JPEG quality 4 (inferred from slider position), XCLK 20 MHz.

Brightness, contrast, saturation and AE level: 0. Special effect: none.
AWB and AWB gain: on; WB mode: auto. Sensor AEC, DSP AEC and AGC: on. Gain ceiling: 2×.
BPC: off; WPC: on; raw gamma: off; lens correction: on.
Horizontal mirror, vertical flip, downsize/DCW and color bar: off. Flash LED: off.

The advanced register, clock-divider and crop fields shown in the screenshots match CameraWebServer's default input values; they are not evidence that those commands were applied. Standard UXGA timing/window is retained. No arbitrary register write or 320×240 crop is applied.

Physical lens focus is unchanged. Automatic exposure, white balance and gain remain enabled as requested, so their effective values can change with lighting.

Upload camera2/camera2.ino to camera 2. Camera 1 and the S3 are unchanged. Check the serial profile confirmation and a downloaded JPEG after upload. Higher resolution/quality can increase capture time and file size; performance must be checked on hardware.
