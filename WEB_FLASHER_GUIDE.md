# Zero-Code Web Flasher & CLI Flashing Guide

This guide explains how to flash **Revel NHL Goal Light** (`v1.1.0.24-beta`) onto an **ESP32-S3 SuperMini (`S3FH4R2`)** using either the **1-click browser Web Flasher** (ESP Web Tools) or the included **USB-C CLI flasher script** (`flash_device.sh`).

---

## 1. Browser Web Flasher (ESP Web Tools — Zero Code)

The repository already includes ready-to-host ESP Web Tools sites in:
- [web_flasher/index.html](web_flasher/index.html) & [web_flasher/manifest.json](web_flasher/manifest.json)
- [docs/index.html](docs/index.html) & [docs/manifest.json](docs/manifest.json) (deployed to GitHub Pages at `https://revelrob.github.io/NHLGoalLight/`)

### User Experience
1. **Plug In**: Connect the **ESP32-S3 SuperMini** to your PC/Mac via a USB-C data cable. *(If using Carrier PCB `Rev 4.10`, leave `JP_D1` open so external 5V never back-feeds into your computer.)*
2. **Open Flasher**: Visit the Web Flasher page in **Google Chrome**, **Microsoft Edge**, **Brave**, or **Opera** (Web Serial requires HTTPS or `localhost`).
3. **1-Click Install**: Click **Install**, choose the ESP32-S3 serial port (`USB JTAG/serial debug unit`), and wait for flash erase + write to reach 100%.

### Manifest Layout (`docs/manifest.json` & `web_flasher/manifest.json`)

```json
{
  "name": "NHL Goal Light",
  "version": "1.1.0.24-beta",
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
- `firmware.bin` (`0x10000` — also used for manual OTA uploads in the Web Portal)
- `merged.bin` (`0x0000` — single-file factory image for CLI/desktop flashers; **do not upload `merged.bin` via Web OTA**)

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

### Option A: PlatformIO (`platformio.ini`)
From `Firmware/`:
```bash
pio run -e esp32s3_super_mini
```
*(Other configured environments: `seeed_xiao_esp32c3`, `esp32dev`.)*

### Option B: Merging Binaries Manually (`esptool`)
```bash
python -m esptool --chip esp32s3 merge-bin \
  -o docs/builds/merged.bin \
  --flash-mode dio \
  --flash-freq 40m \
  --flash-size 4MB \
  0x0000 bootloader.bin \
  0x8000 partitions.bin \
  0xe000 boot_app0.bin \
  0x10000 firmware.bin
```

---

## 4. Offline / Alternative Desktop Flashers

- **Adafruit WebSerial ESPTool** (`https://esp.huhn.me/`): Flash `merged.bin` at `0x0`, or `firmware.bin` at `0x10000`.
- **Espressif Flash Download Tools (Windows)**: Flash `merged.bin` at `0x0` (`DIO`, `40MHz`, `4MB`).
- **Over-the-Air (OTA) Once Online**: Use the **System** tab in the Web Portal (`1-Click Direct Cloud OTA` or `Manual OTA Upload` with `firmware.bin`).
