# Zero-Code Web Flasher, Improv Wi-Fi & CLI Flashing Guide

This guide explains how to flash **Revel NHL Goal Light** (**Stable `v1.1.0.6`** or **Beta / Pre-release `v1.1.0.34-beta`**) onto an **ESP32-S3 SuperMini (`S3FH4R2`)** using either the **1-click browser Web Flasher** (ESP Web Tools + **Improv Wi-Fi Serial**) or the included **USB-C CLI flasher script** (`flash_device.sh`).

---

## 1. Browser Web Flasher (ESP Web Tools + Improv Wi-Fi — Zero Code)

The repository hosts ready-to-use ESP Web Tools sites in:
- [docs/flasher/index.html](docs/flasher/index.html) (published via GitHub Pages at **`https://revelrob.github.io/NHLGoalLight/flasher/`**)
- [web_flasher/index.html](web_flasher/index.html) & [docs/index.html](docs/index.html)
- Channel manifests in [docs/manifest-stable.json](docs/manifest-stable.json) (`v1.1.0.6`) and [docs/manifest-beta.json](docs/manifest-beta.json) (`v1.1.0.34-beta`), synced with `web_flasher/`.

### User Experience
1. **Plug In**: Connect the **ESP32-S3 SuperMini** to your PC/Mac via a USB-C data cable. *(If mounted on Carrier PCB `Rev 4.12`, leave `JP_D1` open so external 5V never back-feeds into your computer.)*
2. **Choose Channel**: Visit `https://revelrob.github.io/NHLGoalLight/flasher/` in **Google Chrome**, **Microsoft Edge**, **Brave**, or **Opera** (Web Serial requires HTTPS or `localhost`), and pick either:
   - **🛡️ Stable (`manifest-stable.json` — `v1.1.0.6`)** *(recommended for tested daily operation)*
   - **🧪 Beta / Pre-release (`manifest-beta.json` — `v1.1.0.34-beta`)** *(latest display, sync, LED, and `1.9 MB` Dual-OTA features)*
3. **1-Click Install**: Click **Install**, choose the ESP32-S3 serial port (`USB JTAG/serial debug unit`), and wait for write to reach 100%. *(If upgrading from an older `1.25 MB` partition firmware to unlock the `1.9 MB` `min_spiffs` Dual-OTA layout, leave **"Erase device"** unchecked to preserve your Wi-Fi credentials and settings stored in NVS at `0x9000`.)*
4. **Configure Wi-Fi Over USB (Improv Wi-Fi Serial)**: Right after flashing finishes, `esp-web-tools` detects **`ImprovSerial.h`** on `115200` baud and prompts you to enter your home Wi-Fi SSID and password over USB — then displays a direct **Visit Device** link to open the Web Portal immediately (SoftAP `NHL-Goal-Light-Setup` remains available as a backup if skipped).

### Manifest Layout (`manifest-stable.json` & `manifest-beta.json`)

```json
{
  "name": "NHL Goal Light (Beta)",
  "version": "1.1.0.34-beta",
  "home_assistant_domain": "esphome",
  "new_install_prompt_erase": true,
  "builds": [
    {
      "chipFamily": "ESP32-S3",
      "parts": [
        { "path": "builds/bootloader.bin", "offset": 0 },
        { "path": "builds/partitions.bin", "offset": 32768 },
        { "path": "builds/boot_app0.bin", "offset": 57344 },
        { "path": "builds/firmware.bin", "offset": 65536 }
      ]
    }
  ]
}
```

Binary artifacts live in `docs/builds/` and `web_flasher/builds/`:
- `bootloader.bin` (`0x0000`)
- `partitions.bin` (`0x8000`)
- `boot_app0.bin` (`0xE000`)
- `firmware.bin` (`0x10000` — latest Beta app binary, also used for manual Web OTA uploads)
- `builds/stable/firmware.bin` (`0x10000` — Stable app binary referenced by `manifest-stable.json`)
- `merged.bin` (`0x0000` — single-file factory image for CLI/desktop flashers; **do not upload `merged.bin` via Web OTA**)

> [!NOTE]
> **GitHub Actions Automation (`.github/workflows/release.yml`)**: Pushing a `v*` release tag compiles `NHL_Goal_Light.ino` in CI, attaches `firmware.bin` + `merged.bin` to the GitHub Release, and updates the Web Flasher manifests automatically.

---

## 2. Local USB-C CLI Flashing (`flash_device.sh`)

For factory-fresh or bricked **ESP32-S3 SuperMini (`S3FH4R2`, 4MB Flash)** boards on macOS, run [flash_device.sh](flash_device.sh) from `Firmware/`:

```bash
./flash_device.sh
```

What `flash_device.sh` does:
1. Releases any active `serial-monitor` locks and waits for `/dev/cu.usbmodem*` in Bootloader Mode (**Hold `0` (`BOOT`) $\rightarrow$ tap `RST` $\rightarrow$ release `0`**).
2. Runs `esptool --chip esp32s3 --baud 460800 erase_flash`.
3. Writes `docs/builds/merged.bin` at `0x0` with **`--flash_mode dio --flash_freq 40m --flash_size 4MB`**.

---

## 3. Compiling Firmware Binaries

### Option A: Arduino CLI (Reference Build Command)
From `Firmware/`:
```bash
python3 scripts/build_web_portal.py
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=4M,PartitionScheme=min_spiffs \
  --output-dir NHL_Goal_Light/build NHL_Goal_Light/NHL_Goal_Light.ino
```
*(In `v1.1.0.34-beta`, `firmware.bin` uses `1,293,603 / 1,966,080 bytes` (`65%`, `~656.7 KB` free) on the `min_spiffs` `1.9 MB` Dual-OTA layout, leaving substantial headroom while keeping NVS at `0x9000` compatible with upgrades.)*

### Option B: PlatformIO (`platformio.ini`)
From `Firmware/`:
```bash
pio run -e esp32s3_super_mini
```
*(Other configured environments: `seeed_xiao_esp32c3`, `esp32dev`.)*

### Option C: Merging Binaries Manually (`esptool v5.1.0+`)
```bash
esptool --chip esp32s3 merge-bin \
  -o docs/builds/merged.bin \
  --flash-mode dio \
  --flash-freq 40m \
  --flash-size 4MB \
  0x0000 docs/builds/bootloader.bin \
  0x8000 docs/builds/partitions.bin \
  0xe000 docs/builds/boot_app0.bin \
  0x10000 docs/builds/firmware.bin
```

---

## 4. Offline / Alternative Desktop Flashers

- **Adafruit WebSerial ESPTool** (`https://esp.huhn.me/`): Flash `merged.bin` at `0x0`, or `firmware.bin` at `0x10000`.
- **Espressif Flash Download Tools (Windows)**: Flash `merged.bin` at `0x0` (`DIO`, `40MHz`, `4MB`).
- **Over-the-Air (OTA) Once Online**: Use the **System** tab in the Web Portal (`Firmware & Updates` auto-check with Stable/Beta channel selector + 1-Click Cloud OTA, or `Manual OTA Upload` with `firmware.bin`).
