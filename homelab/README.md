# OpenUTM Results Viewer

Copy this homelab directory to the server, including the site directory. From the homelab directory run

```sh
docker compose up -d
```

Open `http://<server-IP>:8088`. If that port is taken, run `UTM_VIEWER_PORT=8090 docker compose up -d` and open port 8090.

After a run, choose **Download data CSV** on the ESP32 console. Bring that file home, open the viewer and choose **Import test**. The browser reads the file locally. Keep the CSV to reopen the test after a refresh or on another device.

Hover over either graph or use the sample slider to inspect the same sample in both plots and the records table. **Raw** shows the sensor counts and pulse columns available in the file. Recorded stress and strain take priority. Missing values are calculated when the file contains the required method and specimen dimensions. Export details shows additional file metadata. **Export PDF** opens a dedicated A4 report with setup, results, curves and export details. Choose **Save as PDF** in the print dialog.

For a quick local review, open `site/index.html` directly in a browser.
