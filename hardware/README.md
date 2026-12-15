# Controller wiring

[Open the editable Cirkit Designer project](https://app.cirkitdesigner.com/project/fb395196-f5fc-47d4-b939-08d4688d4142) · [Full-resolution circuit export](circuit.png) · [Perfboard layout](perfboard.svg)

The PNG preserves the original drawing. The layout and connector numbers below are a proposed build for isolated-pad 2.54 mm perfboard. They have not been bench-tested. Check the physical modules before cutting wire.

![Component-side placement and signal routes](perfboard.svg)

## Check these details first

- **HX711** — The drawing leaves VDD open. If your board matches the [SparkFun split-supply schematic](https://cdn.sparkfun.com/datasheets/Sensors/ForceFlex/SparkFun_HX711_Load_Cell_v11.pdf), VCC powers the analog section and VDD sets the logic voltage. For the translated 5 V side shown here, supply both at 5 V. If the board has only VCC, check its schematic. A board with 3.3 V digital logic needs a different signal path.
- **DRO** — Tracing the drawing from top to bottom gives DATA, CLK, GND, 3V3. The legend describes the cable colors in reverse order. Verify the cable with a meter before applying power. Do not feed the scale from two supplies.
- **Stop** — Opening the A0 loop requests a firmware stop. It leaves driver power connected. Keep the machine unloaded and motion secured during wiring checks. A loaded machine needs an independently assessed emergency stop and a way to prevent unintended crosshead movement, including on power loss.
- **Drivers** — Confirm the input current, polarity and pulse requirements on the actual units before connecting Nano outputs. Use a suitable buffer if the inputs exceed the Nano's per-pin or combined current ratings. The switch pictures are illustrative.

## Connector schedule

Proposed order from pin 1, viewed from the component side. Mark pin 1 with a paint dot on both halves. Use keyed plugs and label the cable ends. The pin numbers below refer to this new harness. Match the far end by signal name.

| Plug | Pins in order | Destination |
| --- | --- | --- |
| J1 · Load cell | E+, E−, A+, A− | HX711 excitation and channel A. Drawing notes red, brown, orange, yellow respectively. Verify the cell data sheet. |
| J2 · DRO | DATA, CLK, GND, 3V3 | S3 GPIO9, GPIO8, GND, 3V3 respectively. Drawing notes red, white, green, black. |
| J3 · Camera 1 | 5V, GND, trigger | S3 GPIO4 to camera U0T / GPIO1 |
| J4 · Camera 2 | 5V, GND, trigger | S3 GPIO5 to camera U0T / GPIO1 |
| J5 · Supply | 5V, GND | Regulated buck output only |
| J6 · Panel | UP, DOWN, SPEED, LOWER, UPPER, STOP, GND | Nano D8, D9, D10, D11, D12, A0, GND. First three normally open, last three switches normally closed. Each contact returns to GND. |
| J7 · Left driver | PUL+, PUL−, DIR+, DIR−, ENA+, ENA− | D2, GND, D4, GND, D6, GND |
| J8 · Right driver | PUL+, PUL−, DIR+, DIR−, ENA+, ENA− | D3, GND, D5, GND, D7, GND |
| J9 · Resets | S3 EN, GND, Nano RST, GND | Two normally open buttons as drawn, or one two-pole momentary switch. Keep reset signals separate. |

## Four internal signal wires through the translator

Connect LV to S3 3V3, HV to regulated 5 V and both grounds to logic ground. Check channel directions on the actual board. The RX and TX labels on some converters describe different circuits.

| Source | Direction | Destination |
| --- | --- | --- |
| S3 GPIO11 TX | LV → HV | Nano D0 RX |
| Nano D1 TX | HV → LV | S3 GPIO10 RX |
| S3 GPIO7 | LV → HV | HX711 SCK |
| HX711 DAT | HV → LV | S3 GPIO6 |

Use removable links on D0/D1 for Nano programming. Disconnect each camera trigger while flashing that camera. Verify the UART at 115200 baud and the HX711 data levels before running both together.

## Soldering order

1. Dry-fit the modules on female headers. Leave both USB ports accessible, keep the antenna clear of wiring and metal, and reserve room for standoffs and connector removal. Mark the same corner on both sides before flipping the board. Tack one pin per strip, check alignment, then finish the headers with modules removed.
2. Mount the buck separately. Bring its regulated output to J5. Run paired 5 V and GND branches from the distribution point to each camera, the S3 5V pin, the Nano 5V pin and the 5 V interface circuitry. Use wire and terminals rated for each branch and total current. Keep the sensor return out of the camera current path. Feed each driver directly from the external power distribution with its own supply and return. Keep motor phases off the perfboard.
3. On the solder side, use insulated solid-core hookup wire for fixed signals (26–28 AWG is convenient). Strip only the ends. Run short links first and cross insulated wires at right angles where needed. Use flexible stranded wire with strain relief for external cables. Avoid long solder bridges.
4. Start at J1. Twist A+ with A− and E+ with E− separately. Keep them short and away from the buck and motor cables. Wire the translator, DRO and cameras next. Finish the panel and drivers. Pair each PUL, DIR and ENA line with its own signal return. Keep the driver supply return separate from these wires.
5. With all sources disconnected, check continuity pin by pin and test for shorts between rails and adjacent pads. Check the buck output before connecting J5. With drivers disconnected, use a current-limited supply and verify socket voltages in stages. The 3V3 rail appears after the S3 is fitted. Isolate external power before USB programming unless the exact boards support simultaneous supplies.
6. Check force zero with cameras idle and again while both save images. Check the DRO direction, panel states and each opened NC loop with motor power isolated. Verify pulse pairs with a scope or logic analyzer before connecting drivers.

Pin references are in the [S3 sketch](../firmware/controller/controller.ino), [UART link](../firmware/controller/motor_link.h), [DRO](../firmware/controller/dro.h), [HX711](../firmware/controller/load_cell.h) and [Nano sketch](../firmware/nano_motor/nano_motor.ino).

## Original circuit

![Cirkit Designer wiring export](circuit.png)
