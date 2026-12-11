# OpenUTM Results Viewer

Review tensile, compression and three-point bending tests in a browser. The viewer reads OpenUTM CSV files locally and works with the testing machine powered off.

## Open a test

1. Open [index.html](index.html) in your browser. This standalone copy includes the viewer, styles and a simulated test.
2. Select **Import test** and choose a CSV exported using **Download data CSV** on the controller. You can also try [demo.csv](demo.csv).
3. Hover over a graph or move the sample slider to inspect the corresponding row. Select **Raw** for recorded sensor counts and motor pulses.
4. Select **Export PDF** and choose **Save as PDF** in the print dialog.

The viewer uses recorded stress and strain where available. It can calculate missing values when the file includes the test method and required specimen dimensions. Keep the CSV to reopen the test later.

## Host the viewer

Serve the contents of [site/](site/) with any static web server. To use the included Docker Compose configuration, run these commands from the repository root:

```sh
cd results-viewer
docker compose up -d
```

Open `http://localhost:8088` on the host, or use the host's address from another device. To select another port, run `UTM_VIEWER_PORT=8090 docker compose up -d` in the same directory.

## Edit the viewer

Edit the HTML, CSS and JavaScript in [site/](site/), then open [site/index.html](site/index.html) to preview your changes. Docker Compose serves that same directory. The top-level HTML file is a separate, self-contained snapshot.
