# Millard North Pace Lights

ESP32 firmware and phone control page for the DIY LED pace lights (25-yard pool, 1 to 6 lanes, up to 10 swimmers per lane, race splits per 25).

## What's in this folder

| Path | What it is |
|---|---|
| `PaceLights/` | The Arduino sketch. Open `PaceLights.ino` in the Arduino IDE. |
| `PaceLights/pace_lights.cpp` | Wi-Fi, web server, LED output, saved settings. |
| `PaceLights/pace_logic.h` | The pace math (same as the simulator). |
| `PaceLights/web_page.h` | The control page, built from `web/control.html`. Don't edit by hand. |
| `web/control.html` | The phone control page. |
| `tools/embed_page.py` | Run `python3 tools/embed_page.py` after changing `web/control.html`. |
| `test/` | Checks that the firmware pace math matches the page, plus a stand-in controller for testing the page on a computer. |

## Load the code from a phone (no computer needed)

GitHub builds the code automatically every time a file here changes (see the **Actions** tab).

1. On your phone, open this repository, tap **Releases > Latest firmware**, and download **PaceLights-full.bin**.
2. Connect the ESP32 to the phone with a USB-C cable (or USB-C OTG adapter for micro-USB boards).
3. Open **ESPFlash** (or **ESP32_Flasher**) from the Play Store, pick **PaceLights-full.bin**, set the address to **0x0** if it asks, and flash. If it sits on "Connecting...", hold the board's **BOOT** button until it starts.
4. Unplug and power the board, then follow **Use it** below.

## Load the code from a computer (Arduino IDE, about 20 minutes)

1. Install **Arduino IDE 2** from arduino.cc/en/software.
2. **File > Preferences > Additional boards manager URLs**, paste:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
3. **Tools > Board > Boards Manager**, search **esp32**, install **esp32 by Espressif Systems**.
4. **Tools > Manage Libraries**, install **FastLED** (3.9 or newer) and **ArduinoJson** (7.x).
5. Open `PaceLights/PaceLights.ino`.
6. **Tools > Board > esp32 > ESP32 Dev Module**. Plug the ESP32 in with a USB data cable and pick its port under **Tools > Port**.
7. Click **Upload** (the arrow). If it sits on "Connecting...", hold the **BOOT** button on the board until it starts.

## Use it

1. Power the box. On your phone, join Wi-Fi **MN-PaceLights** (the password is set by the repository secret AP_PASS: Settings > Secrets and variables > Actions; 8+ characters, then re-flash).
2. The control page opens by itself. If not, go to **http://192.168.4.1**.
3. First time: open **Light settings and wiring test**, set **LEDs per lane** (686 for 30 LEDs/m strip, 1372 for 60 LEDs/m, 1500 for five uncut 5 m reels) and tap **Run wiring test**.
4. Strip layout (five 5 m reels joined end to end): **LEDs per meter** 60, **LEDs per reel** 300, **Gap at joins** 14 (inches of dark connector between reels), **Lights line up at** Far wall. The last LED sits against the far wall and the lights count back from there; LEDs that land on the start wall or deck stay dark. The wiring test lights the whole strand, a different color each yard (red, orange, yellow, green, blue, repeating), so a red yard starts at 0, 5, 10, 15 and 20 yards: check those against the pool markings.

### Adding lanes

1. Wire the new lane (see **Wiring** below) and set **Lanes** at the top of the page.
2. Under **Light settings and wiring test**, each lane has its own row: **LEDs** (leave blank to use LEDs per lane, or type a count if that lane has fewer reels for now) and **strip cable at far wall**.
3. Changing the number of lanes or a lane's LEDs restarts the controller (about 5 seconds). The app reconnects by itself.
4. Run the wiring test: every lane in use lights the yard colors.

Only lanes in use get LED data, so 1 or 2 lanes update faster than 6.

### Pick what the lights run

Each lane card has a **Lights run** picker: **Pace**, **By repeat**, **Race splits** or **Underwater**. The lights run only the mode you pick; the settings for the others stay saved for when you switch back.

- **Pace**: everyone holds the Pace tile, or their own time under **Swimmers** (individual pace).
- **By repeat**: each repeat holds its own time (broken 200 IM, descend sets).
- **Race splits**: swimmers with splits follow them; the rest hold Pace.
- **Underwater**: the light runs the underwater distance off the push-off wall, then goes dark.

### Pace by repeat (broken 200 IM, descend sets)

On a lane card, open **Pace by repeat** and tap **Broken 200 IM (4x50 on 1:00)**, or type a list in the quick-set box:
`4x50 @1:00 hold 29,31,35,30`. Each repeat leaves on the interval and holds its own time (repeat 1 = 29, repeat 2 = 31, ...). If there are more reps than times, the list starts over, so `8x50 @1:00 hold 29,31,35,30` is two broken IMs. Swimmers with race splits keep their splits. For a straight 200 IM with no rest, use **Race pace** instead: Distance 200, Reps 1, and 8 splits.

### Underwaters (kick off the wall)

On a lane card, open **Underwaters**, set the distance (up to 15 yd), the speed in yards per second and the interval, and tap **Use underwaters**. Or type `10x25 @:30 uw 15 at 2.5` in the quick-set box. Each repeat, the light leaves the push-off wall at that speed, runs the underwater distance and goes dark at the breakout; the next swimmer goes on the spacing, and the next repeat leaves on the interval. Distance 25 alternates walls; Distance 50 pushes off the start wall every time. 15 yd at 2.5 yd/s = 6.00 s (same speed as a 20.00 50 free). **Turn off** (or any quick set with `hold`) goes back to normal pace.

## Track mode (sprints and jumps)

Lane 1's strip can be laid along a track or a jump runway. At the top of the page, set **Sport** to **Track**. Distances are in meters from the strip's start end (the end the athlete runs from). If the data cable is at the far end, check **strip cable at the finish end** under Light settings. The strip length comes from **LEDs per meter**, **LEDs per reel** and **Gap at joins** (five 5 m reels at 60/m with 14 in gaps = 26.4 m).

Tap **Go**: a red block at the start end blinks the countdown (3 s by default), then a green flash means go. **Stop** goes back to the start.

- **Block start**: distance and goal time from the blocks (for example 25 m in 3.90). The light speeds up like a sprinter (Quick, Normal or Gradual) and reaches the finish at the goal time; Even pace holds one speed. Reaction delays the light after the green flash.
- **Flying start**: the athlete starts the run-in distance before the strip and runs it with no lights in the run-in time (the delay); the start of the strip glows while they come. The light then leaves the start of the strip and runs the lit distance in the lit time. **Lit pace = run-in pace** sets the lit time to the same speed.
- **Jump approach** (triple or long jump): every foot strike lights where and when it should land, then the hop and step landings for a triple jump. Each athlete has their own plan: set the **Number of steps** (every foot contact, takeoff included: an 8-stride approach is 16 steps), then enter each step's **length** (m, from the previous foot contact; step 1 from the start mark) and **time** (s; step 1 from first movement on the green flash). The last step is the takeoff on the board. For a triple jump, also enter the hop and step lengths and air times. The page adds it all up: total approach, where each foot lands and when. Changing the number of steps adds or removes steps at the start of the run. **Suggest a starting plan** fills the table from approach length and speed at the board, if you want a starting point. **Board at** is where the board is along the strip; steps before the strip stay dark. During the countdown the strip shows each foot spot dimly.

The simulator page has the same Track mode, for trying setups without the lights.

## Phone app and Bluetooth

- **Android (and Chrome on a computer):** open **https://amc1285.github.io/pace-lights/app.html** in Chrome, tap the menu (⋮) → **Install app**. Open the app, tap **Connect by Bluetooth** and pick **MN-PaceLights**. The phone stays on its normal Wi-Fi or cell data. Bluetooth reaches about 30–50 ft.
- **iPhone:** iPhones can't use Bluetooth from a web app, so join the **MN-PaceLights** Wi-Fi as before. In Safari at 192.168.4.1, tap **Share → Add to Home Screen** for an app icon.
- **Simulator for coaches (no lights needed):** https://amc1285.github.io/pace-lights/simulator.html
- After changing `web/control.html`, run `python3 tools/embed_page.py` and `python3 tools/make_site.py`.

## Wiring

### Gledopto Elite GL-C-618WL (default board, lanes 1-4)

The level shifter is built in: no breadboard, chip, resistor or 5V USB converter.

- DROK 12V out → the board's power screw terminals (V+ / V−).
- Each lane's lead → one output terminal: red → V+, green → DATA, black and white (BI) → GND.
- Outputs: lane 1 = IO16, lane 2 = IO12, lane 3 = IO4, lane 4 = IO2. The firmware turns on the board's output relay (GPIO18) at power-up.
- Flash over the board's USB-C port, powered from a wall charger. In the app, Light settings → **Controller board** must say Gledopto (the default).

### ESP32 + SN74AHCT125 chip (lanes 1-6)

Pick **ESP32 + level-shifter chip** under Light settings → Controller board.

Power path: Craftsman battery adapter → watt meter → DROK converter (in) → DROK 12V out → one 7.5A fuse per lane → that lane's strip +12V and GND. Run the 18AWG cable along the deck to the far wall and connect it to the far end of the strip too (+12V and GND).

ESP32 power: DROK 12V out → 12V-to-5V USB converter → USB cable → ESP32.

Data (74AHCT125 level shifter):

| 74AHCT125 pin | Connect to |
|---|---|
| 14 (VCC) | ESP32 **5V** pin |
| 7 (GND) | Ground |
| 1 (1OE) | Ground |
| 2 (1A) | ESP32 **GPIO18** (lane 1) |
| 3 (1Y) | 330 Ω resistor → strip **DI** (data in) |
| 4, 10, 13 (other OE) | Ground |
| 5 (2A) / 6 (2Y) | Lane 2: GPIO17 in / 330 Ω → lane 2 DI out |
| 9 (3A) / 8 (3Y) | Lane 3: GPIO16 in / 330 Ω → lane 3 DI out |
| 12 (4A) / 11 (4Y) | Lane 4: GPIO19 in / 330 Ω → lane 4 DI out |

Lanes 5-6 use a second chip wired the same way, on GPIO21 and GPIO22. Inputs for lanes you haven't built yet can stay wired to the ESP32: the firmware holds unused lane pins low.

| Lane | 1 | 2 | 3 | 4 | 5 | 6 |
|---|---|---|---|---|---|---|
| ESP32 pin | 18 | 17 | 16 | 19 | 21 | 22 |

Strip: WS2815 has four wires: +12V, GND, DI (data) and BI (backup data). At the start of the strip connect **BI to GND**. Put a 1000 µF capacitor across +12V and GND at the strip input (stripe side to GND).

**All grounds must connect**: battery/DROK ground, ESP32 GND, level shifter GND and strip GND.

## Notes

- The ESP32 keeps the clock. Phones only send settings and Start/Pause, so the lights stay on time if a phone locks or leaves.
- Settings are saved on the ESP32 and come back after power off.
- The pace math in `pace_logic.h` was checked against the control page on 1,719 sample times (`test/`), with 0 differences.
- The track math was checked the same way on 1,951 sample times (`test/track_test.cpp` and `test/track_test.js`), with 0 differences.
