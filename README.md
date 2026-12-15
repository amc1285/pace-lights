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

## Phone app and Bluetooth

- **Android (and Chrome on a computer):** open **https://amc1285.github.io/pace-lights/app.html** in Chrome, tap the menu (⋮) → **Install app**. Open the app, tap **Connect by Bluetooth** and pick **MN-PaceLights**. The phone stays on its normal Wi-Fi or cell data. Bluetooth reaches about 30–50 ft.
- **iPhone:** iPhones can't use Bluetooth from a web app, so join the **MN-PaceLights** Wi-Fi as before. In Safari at 192.168.4.1, tap **Share → Add to Home Screen** for an app icon.
- **Simulator for coaches (no lights needed):** https://amc1285.github.io/pace-lights/simulator.html
- After changing `web/control.html`, run `python3 tools/embed_page.py` and `python3 tools/make_site.py`.

## Wiring (1 lane)

Power path: Craftsman battery adapter → watt meter → DROK converter (in) → DROK 12V out → 7.5A fuse → lane strip +12V and GND. Run the 18AWG cable along the deck to the far wall and connect it to the far end of the strip too (+12V and GND).

ESP32 power: DROK 12V out → 12V-to-5V USB converter → USB cable → ESP32.

Data (74AHCT125 level shifter):

| 74AHCT125 pin | Connect to |
|---|---|
| 14 (VCC) | ESP32 **5V** pin |
| 7 (GND) | Ground |
| 1 (1OE) | Ground |
| 2 (1A) | ESP32 **GPIO18** (lane 1) |
| 3 (1Y) | 330 Ω resistor → strip **DI** (data in) |
| 4, 10, 13 (other OE) and 5, 9, 12 (other inputs) | Ground until you add lanes 2-4 (GPIO17, 16, 19). Lanes 5-6 use a second chip on GPIO21, 22. |

Strip: WS2815 has four wires: +12V, GND, DI (data) and BI (backup data). At the start of the strip connect **BI to GND**. Put a 1000 µF capacitor across +12V and GND at the strip input (stripe side to GND).

**All grounds must connect**: battery/DROK ground, ESP32 GND, level shifter GND and strip GND.

## Notes

- The ESP32 keeps the clock. Phones only send settings and Start/Pause, so the lights stay on time if a phone locks or leaves.
- Settings are saved on the ESP32 and come back after power off.
- The pace math in `pace_logic.h` was checked against the control page on 1,719 sample times (`test/`), with 0 differences.
