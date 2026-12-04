# rsDeck for the Seeed Wio Tracker L2 / L2 Pro

The rsDeck Standalone LXMF messenger (Ratspeak, Reticulum) on the Seeed Studio
Wio Tracker L2 and L2 Pro: Wio-S3 module (ESP32-S3, 16 MB flash, 8 MB octal
PSRAM, SX1262), 3.2" 320x240 touchscreen, L76K GNSS, speaker, microSD.

Built from the `wio-tracker-l2-pro` branch, which sits on top of the Retia badge
port (`retia-badge`). Everything board-specific is behind `-DWIO_TRACKER_L2`;
the T-Deck and badge builds are unchanged in behaviour.

> **Status (2026-12-04, one L2 Pro, read from its serial log):** flashed and
> running. At boot: expander, LittleFS, SX1262 online, GT911 found at `0x5D`,
> battery ADC (4.18 V on USB), ES8311 codec configured, GNSS sentences parsed
> at 9600 baud. A person then set it up by touch (name, time zone) and used
> the tab bar: taps on all five tabs were logged inside the tab that opened,
> so the touch mapping is right as built. **WAKE** woke the screen. Four
> announces went out, and the SX1262 reported each one sent after about
> 450 ms, the calculated airtime. It ran 97 minutes with no reset and a flat
> heap. **Not yet confirmed:** that another node hears those announces, or
> that this one receives anything (no other node was heard); the **USER**
> button; swipes; the speaker; and the SD card, which was never detected (it
> is not known whether one was in the slot). Nobody has reported how the
> screen looks; that someone could navigate it by touch suggests it is
> upright and readable. The unit ran a build with `-DWIO_L2_TOUCH_DEBUG`; the
> release image is the same source without that flag and has not been
> flashed.

---

## Before you flash

- **It transmits.** The defaults are 914.875 MHz, 125 kHz, SF7, CR 4/8 and
  17 dBm, and the first announce goes out a few seconds after first-run setup,
  before Settings is reachable. That frequency is inside the 902–928 MHz band
  used for LoRa in the US and Canada. Check what your country allows. If it
  does not allow this, change `LORA_DEFAULT_FREQ` and the lines below it in
  `src/config/BoardConfig_wio_l2.h` and build your own image.
- Fit the LoRa antenna before you power the board.
- Flashing **erases the Meshtastic firmware** the L2 ships with. Save the
  device's flash first, as shown below.

---

## Image — `dist/rsdeck-wio-tracker-l2.factory.bin`

A complete factory image (bootloader + 16 MB partition table + app), built with
the commands below. `dist/` is not tracked by git; built images are attached
to the repository's releases. Flashing it
**erases the Meshtastic firmware** the L2 ships with and makes the device a
dedicated rsDeck messenger. To go back, flash Meshtastic again from
flasher.meshtastic.org.

```bash
pip install esptool
esptool --chip esp32s3 --port <PORT> --before default-reset --after watchdog-reset \
    write-flash 0x0 dist/rsdeck-wio-tracker-l2.factory.bin
```

Use `--after watchdog-reset`, not `hard-reset`: on the unit this was tested on,
esptool's RTS hard reset left the chip sitting in the ROM loader ("waiting for
download"), while a watchdog reset boots the app. Pressing **RST** also works.

Before the first flash, save what is on the device, so that the Meshtastic
node identity and settings can be put back:

```bash
esptool --chip esp32s3 --port <PORT> read-flash 0 0x1000000 l2-original-flash.bin
```

The L2 has native USB. If the port will not sync, put it in ROM download mode:
hold **USER**, tap **RST**, release **USER**, then flash with
`--before no-reset`.

**Serial monitors can knock it into the ROM loader.** The ESP32-S3's USB serial
port treats RTS high with DTR low as "reset", so a monitor that opens the port
and then drops DTR (pyserial with `dtr = False`, for one) resets the board, and
it can come back up in download mode. Open the port with DTR and RTS both
asserted and leave them alone. If it does end up in the loader, press **RST**,
or run `esptool --before no-reset --after watchdog-reset chip-id`.

Build: `pio run -e wio_tracker_l2`, then merge:

```bash
B=.pio/build/wio_tracker_l2; BOOTAPP0=$(find ~/.platformio -name boot_app0.bin | head -1)
esptool --chip esp32s3 merge-bin -o dist/rsdeck-wio-tracker-l2.factory.bin \
    0x0 $B/bootloader.bin 0x8000 $B/partitions.bin 0xe000 $BOOTAPP0 0x10000 $B/firmware.bin
```

---

## Controls

The L2 has a touchscreen and two buttons, and no keyboard or trackball.

| Input | Action |
|---|---|
| Tap | Select: tabs, list rows, buttons, on-screen keyboard |
| Drag up/down | Scroll a list |
| Swipe left / right | Left / right arrow key: change the setting being edited, or switch tabs |
| **USER** button, short press | Back / Esc |
| **USER** button, hold 1.2 s | Long-press: "hold to confirm" in Settings; otherwise screen off |
| **WAKE** button | Screen off / on |

Editing a setting: tap the row, swipe left or right to change the value, tap
the same row again to save it, or press **USER** to cancel.

Touch is ignored while the screen is off, so the device is safe in a pocket.
Wake it with either button.

---

## What the port does

| Part | L2 hardware | How it is driven |
|---|---|---|
| Rails and resets | PCA9555 expander, I2C `0x21` | `hal/IOExpander`, brought up first in `Power::enablePeripherals()` |
| Display | NV3031B, QSPI on SPI3, CS `GPIO46` | LovyanGFX 1.2.35 `Panel_NV3031B` (`hal/Display.h`) |
| Backlight | LP5814 LED driver, I2C `0x2C` | `Light_LP5814` in `hal/Display.h` |
| Touch | GT911, I2C `0x5D` | the T-Deck GT911 reader with the L2's coordinate mapping |
| Radio | SX1262, own SPI bus, TCXO 3.0 V, DIO2 RF switch | unchanged `radio/SX1262` |
| SD card | 1-bit SDMMC | `storage/SDStore` through `SD_MMC` |
| Battery | ADS1115 channel 0, 1:2 divider, I2C `0x48` | `hal/Power.cpp` |
| Audio | ES8311 codec, I2C `0x18`, plus speaker amp | `audio/AudioNotify.cpp` |
| GNSS | L76K UART, 9600 baud | `hal/GPSManager`; the rail is on only while GPS is enabled |

Pin numbers are in `src/config/BoardConfig_wio_l2.h`. They were read from the
Meshtastic variant for this board (`variants/esp32s3/seeed_wio_tracker_L2`),
Meshtastic device-ui's `LGFX_WIO_TRACKER_L2.h`, and the Seeed wiki pin table.
None of them has been measured.

Radio defaults are the same house channel as the badge build
(914.875 MHz, 125 kHz, SF7, CR 4/8, 17 dBm), changeable in Settings.

---

## First boot checklist

Watch the serial log (115200 baud) on the first boot and check, in order:

1. `[POWER] ... expander OK` — if it says FAILED, nothing else will work.
2. The boot screen appears, the right way up and in the right colours.
3. `[RADIO] SX1262 online`.
4. `[TOUCH] GT911 found at 0x5D`, and taps land where the finger is. If they
   land mirrored through the centre of the screen, add
   `-DWIO_L2_TOUCH_ROTATE_180` to the env's build flags. `-DWIO_L2_TOUCH_DEBUG`
   prints raw and mapped coordinates.
5. `[SD] ... card ready (SDMMC 1-bit)` with a card inserted.
6. The boot chime plays.
7. `[POWER] Battery x.xx V` is a believable cell voltage.
8. Each button press and swipe prints an `[INPUT]` line.

## Known gaps

- **Text settings cannot be typed.** WiFi SSID and password, TCP host and the
  other text fields in Settings expect a keyboard. The on-screen keyboard is only
  wired into the name screen and the message composer (as on the badge).
- **Long-press actions on list rows** (remove a contact, delete a conversation)
  need a row focused with arrow keys first, which touch cannot do.
- The microphone (ES7243E), the Grove port, the USER LED and USB OTG power are
  left off.
- The Mesh LED (`GPIO43`) is driven low at boot to keep it dark. That assumes
  it is active high; if it stays lit instead, the polarity is the other way.
