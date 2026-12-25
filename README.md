# ARND · Three-layer transparent OLED display

A Freenove ESP32-S3 draws one scene across three stacked transparent OLEDs. In Sunset Run, the car sits on the front glass while the road moves toward you and the sun stays on the rear panel. Move your head sideways to see the separation between layers.

![Afterglow scene previews, with different shades marking the three depth planes](Afterglow.png)

**[Main sketch](ARND5_Afterglow.ino)** · **[Wiring PDF](wiring.pdf)** · **[Parts list](parts.csv)** · **[Interactive preview](Afterglow.html)**

To try it without hardware, download [ARND.zip](ARND.zip), extract it and open **Afterglow.html** in a browser. Select an individual screen to see how the scene is split. The color modes are simulations. The physical OLEDs are monochrome.

## Parts

| Qty | Component | Notes |
|---:|---|---|
| 1 | Freenove ESP32-S3 WROOM board | Leave the camera disconnected. Several GPIOs are shared with it. |
| 3 | 1.51-inch transparent OLEDs | SSD1309, 128 × 56, 3.3 V I²C Type B. Each needs its own four-pad adapter. |
| 1 | ZRX-543 4 × 4 membrane keypad | Passive matrix, eight contacts |
| 1 each | Breadboard and USB data cable | Use a continuous 3.3 V rail and a common ground. |
| 22 | Wire connections | 12 display leads, 8 keypad jumpers, 2 rail feeds, plus bridges if needed |
| 1 set | Nonconductive supports and spacers | Start with roughly 5 mm between display planes and adjust for alignment. |
| As needed | 4.7 kΩ resistors | For missing pull-ups only, one per SDA or SCL line to 3.3 V |

## Wiring

Unplug USB before changing wires. Use the labels on each adapter. Never connect the bare panel ribbon to the breadboard. Verify the available 3.3 V current against the combined load of all three adapters before powering the full stack. The adapter current was not specified.

![Direct wiring for three OLEDs and the keypad](wiring.png)

| Plane | SDA (blue) | SCL (yellow) | Interface |
|---|---:|---:|---|
| 1 · Front | GPIO 1 | GPIO 2 | Wire |
| 2 · Middle | GPIO 4 | GPIO 5 | Wire1 |
| 3 · Rear | GPIO 6 | GPIO 7 | Software I²C |

Connect each adapter's VDD to 3V3 and GND to ground. Keep the three signal pairs separate so all displays can share address 0x3C. The firmware also probes 0x3D. The [optional multiplexer drawing](optional-multiplexer.pdf) records an early alternative that requires different firmware. Use the direct wiring above for the included sketches.

With the keypad facing up and its tail down, this build uses contacts 1–8 from left to right. Connect rows R1–R4 to GPIO 8, 9, 10, 11 and columns C1–C4 to GPIO 12, 13, 14, 15. The passive keypad needs no supply connection. Other ribbon orders exist.

Stack all three screens facing the same way. Align the lit areas, leave the driver boards outside the viewing window and avoid sharply folding the flex cables. Test on a dark background.

## First upload

Download and extract **[ARND.zip](ARND.zip)** for the Arduino folder layout. Open the ARND folder inside. Individual files are also available here for browsing.

1. Install **esp32 by Espressif Systems** in Arduino IDE Boards Manager. The main sketch compiled with version 3.3.12. It uses the bundled Wire library.
2. Choose **ESP32S3 Dev Module** and the board's USB serial port. Open one sketch folder at a time.
3. Start with [OLED_Test](OLED_Test.ino) on GPIO 1 and 2. Expect a rectangle divided into four panes. Disconnect power before adding displays.
4. Run [OLED_Three](OLED_Three.ino) to check the layer numbers and independent cubes. Open Serial Monitor at **115200 baud** and reset to see startup diagnostics.
5. Upload [ARND5_Afterglow](ARND5_Afterglow.ino). The screens show their numbers, then start a 16-second-per-scene slideshow. Press 1 to stay on Sunset Run.

Optional Arduino CLI build from the extracted ARND folder with the ESP32 core installed

~~~sh
arduino-cli compile --fqbn esp32:esp32:esp32s3 ARND5_Afterglow
~~~

## Keypad

| Key | Scene | Key | Scene | Key | Scene |
|---|---|---|---|---|---|
| 1 | Sunset Run | 2 | Saturn | 3 | Midnight Drift |
| 4 | Slipstream | 5 | Floating Shrine | 6 | Oracle |
| 7 | Sky Serpent | 8 | Spiral Galaxy | 9 | Lotus |

**0** restarts the slideshow. **A / B** increase or decrease speed. **C** pauses or resumes. **D** blanks or restores the image while power stays on. **Star / hash** lower or raise contrast.

## How it works

The renderer assigns each point to one of three physical depths. Values above +5 go to the front, below −5 to the rear, and the rest to the middle. Each panel has its own frame buffer. Only changed spans are sent over I²C. The sketch draws into the central 128 × 48 region of the controller memory to leave vertical margins. Adjust offsetX and offsetY for small alignment corrections.

The three panels and keypad were detected on the prototype. Afterglow was compiled and its scenes checked in simulation. Frame rate and alignment depend on the assembled hardware.

## Other sketches and troubleshooting

- [OLED_Cube](OLED_Cube.ino) runs on a single display. [OLED_Orbit](OLED_Orbit.ino) and [OLED_Brightness](OLED_Brightness.ino) test the stack.
- [OLED_Control](OLED_Control.ino) learns rows and columns. [OLED_Keys](OLED_Keys.ino) learns individual switches. Afterglow uses the fixed pin order above and does not import these saved settings.
- [Original collection](ARND5.ino), [miniature scenes](ARND5_Stories.ino) and [rotating models](ARND5_3D.ino) are independent sketches. The [offline 3D viewer](3D-preview.html) shows the rotating models.
- **No response** — isolate one adapter on the known front pair, verify power and signal labels, check pull-ups and inspect the ribbon latch. GPIO 2 also drives the board's blue LED, so its state alone cannot diagnose power.
- **Transfer failed** — shorten jumpers, check the ground rail and reset. The two hardware buses try 400 kHz after initialization and retry at 100 kHz on failure.
- **Wrong key** — check the contact order with the calibration sketches. Press one key at a time.

