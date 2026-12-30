# PocketCam S3 — LilyGO T-Camera S3 Firmware

Ready-to-compile firmware bundle generated from **PocketCam S3 Studio**.

## Hardware Defaults Baked In
- **Wi-Fi Hotspot (SoftAP)**: `PocketCam-S3` / Password: `cam20040`
- **Web Server URL**: `http://192.168.4.1`
- **Frame Size**: `FRAMESIZE_SVGA` (800×600), JPEG quality `12`
- **Default Filter**: `CCD`
- **Storage**: Internal LittleFS ring buffer (max `120` photos)

## Easiest Way: Free Cloud Build (No Installing Anything)
This ZIP already includes a `.github/workflows/build-firmware.yml` auto-builder.
1. Create a new empty repository on [GitHub](https://github.com/new).
2. Unzip this download and upload all files & folders (including the hidden `.github` folder) to your repo.
3. Open the **Actions** tab on GitHub — wait ~2 minutes for **Build PocketCam S3 Firmware** to turn green.
4. Click the finished run and download **`pocketcam-s3-flash-bundle`**.
5. Back in **PocketCam S3 Studio → Flasher**, drop that ZIP in, plug in your board via USB-C, and click **Flash ESP32-S3**!

## Alternative: Local Build (PlatformIO)
1. Install VS Code + PlatformIO extension.
2. Open this folder and run `pio run -e lilygo-t-camera-s3`.
3. Upload directly with `pio run -t upload` (or flash the generated `.bin` files in the **Flasher** tab):
   - `bootloader.bin` at `0x0`
   - `partitions.bin` at `0x8000`
   - `boot_app0.bin` at `0xe000`
   - `firmware.bin` at `0x10000`

## Live Control Without Reflashing
Open **PocketCam S3 Studio → Flasher → Live Serial Console** at `115200` baud to send JSON commands:
```json
{"cmd":"get_config"}
{"cmd":"set_config","apSsid":"MyCam","filterIdx":2,"jpegQuality":10}
{"cmd":"snap"}
{"cmd":"reboot"}
```

## Physical Two-Button Controls
- **BOOT (GPIO 0)**: Short press = Snap photo · Long press = Rapid burst
- **PWR (AXP2101)**: Short press = Cycle Y2K filter · Long press = Toggle Wi-Fi Hotspot Info on OLED
