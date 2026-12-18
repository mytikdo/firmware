# Build and install

Use only the [documented Feather](HARDWARE.md). Use a data cable and stable power. Close serial tools and save settings privately. Identify the board by disconnecting and reconnecting it. Stop for unexpected identifiers, secure boot, encrypted flash, custom layouts or an unknown boot state. Never force a write or erase the entire flash.

## Build locally

Use a POSIX host with Python 3.13 (venv and pip), a C++17 compiler and Node 24. Unpack the source for `v0.4.0-alpha.1` or check out that tag. In its root run the following. First setup and build require internet access. This source release provides no app download.

```sh
python3.13 firmware/dev.py setup
python3.13 firmware/dev.py test
python3.13 firmware/dev.py test-web
node --input-type=module -e "console.log(await (await import('./firmware/tests/web_logic_tests.mjs')).run())"
python3.13 firmware/dev.py build --env feather_s3
python3.13 -m venv .flash
.flash/bin/python -m pip install esptool==5.4.0
APP=firmware/.pio/build/feather_s3/firmware.bin
.flash/bin/python -m esptool --chip esp32s3 image-info "$APP"
.flash/bin/python -m serial.tools.list_ports -v
```

Check for ESP32-S3, TikDo and 0.4.0-alpha.1. The build embeds the web files and includes generated glyphs. Timestamps and tool metadata can vary. Save a private copy of your app and its SHA-256 outside the build folder. This fingerprint detects later changes to your file. It cannot authenticate someone else's build. Use the same shell for the steps below. Run the following and type the identified port at the prompt, for example `/dev/cu.usbmodem1234` on macOS.

```sh
fingerprint() { .flash/bin/python -c 'import hashlib, pathlib, sys; print(hashlib.sha256(pathlib.Path(sys.argv[1]).read_bytes()).hexdigest())' "$1"; }
HASH=$(fingerprint "$APP")
printf 'SHA-256 %s\nUSB port? ' "$HASH"
read -r PORT
```

Choose **one** installation path.

## A. First installation

**Unverified on a factory-new board.** Use only a dedicated matching board where replacing the boot chain is acceptable. Use the board recipe.

```sh
python3.13 firmware/dev.py upload --env feather_s3 --port "${PORT:?}"
```

This recipe includes the TinyUF2 bootloader at 0x0000, partition table at 0x8000, boot_app0 initialization at 0xe000, app at 0x10000 and TinyUF2 at 0x2d0000. NVS starts at 0x9000, the second app at 0x170000 and FFat at 0x310000. Both OTA slots are 0x160000 bytes. Upload replaces boot components and selection metadata. Data may be lost. There is no drag-and-drop UF2 installation.

After a successful upload, compare `fingerprint "$APP"` with the saved hash. If the upload rebuilt the app, inspect and save the exact new file and its hash before continuing. Check the port again. If TikDo is running, go to **Check startup**. If the downloader remains active, use **Verified USB restart** with the exact app just uploaded.

## B. App-only update

Only for a working installation on the identical boot chain with unchanged initial OTA selection and an unencrypted first slot (`ota_0`). You need the exact previous app file and its independently saved SHA-256. Stop if either is missing. Do not use a whole flash dump. The helper leaves NVS and boot components untouched. It cannot verify the entire boot chain or recover lost settings.

With TikDo running, hold the external Setup button for eight seconds and release to enable USB service. Close the monitor. List ports again and select the correct port. Enter the absolute path to the previous app and its saved lowercase hash.

```sh
.flash/bin/python -m serial.tools.list_ports -v
read -r PORT
read -r OLD
read -r OLD_HASH
.flash/bin/python install_app.py update "${PORT:?}" "${APP:?}" "${HASH:?}" \
  --previous "${OLD:?}" --previous-sha256 "${OLD_HASH:?}"
```

The [helper](install_app.py) checks both files, chip, flash security, size, partition table, OTA initialization and the installed app. Check the displayed target hash before typing `TikDo`. It writes only at 0x10000, reads back every app byte and requests a **watchdog reset over USB** only after a match. Do not press Reset as a routine step.

If connection fails **before any write** because the port changed, list ports again. Confirm the same device and repeat the update with the new port. If writing started or the outcome is uncertain, stop. Do not repeat a write to fix a reset problem.

## Verified USB restart

Use this only after a completed upload or update when the same Feather remains in download mode as USB Serial/JTAG (303a:1001). The USB name alone cannot confirm the mode. Setup works only while TikDo runs. Close the monitor, keep USB connected and choose the port again.

```sh
.flash/bin/python -m serial.tools.list_ports -v
read -r PORT
.flash/bin/python install_app.py restart "${PORT:?}" "${APP:?}" "${HASH:?}"
```

This command connects without a preliminary reset, verifies the layout, slot selection and exact app bytes, then requests a [watchdog reset](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/advanced-options.html). It performs no flash write. The watchdog restart was successful on the reference prototype after an RTS reset left the flash stub active. The complete revised helper sequence still needs an end-to-end hardware test.

## Check startup

After restart the USB port can change or disappear in deep sleep. With USB connected, hold the **separate Setup button on GPIO 12** for eight seconds and release. Identify the Feather USB serial port (239a:811b).

```sh
.flash/bin/python -m serial.tools.list_ports -v
read -r PORT
.flash/bin/python -m serial.tools.miniterm "${PORT:?}" 115200 --eol LF
```

Send `status` and check for TikDo 0.4.0-alpha.1. Confirm tasks, time and buttons. Send `sleep on`, quit with Ctrl+] and disconnect USB for sleep testing. Hold Setup for about four seconds and release to open the protected setup portal. **Ignore the BOOT hint on its completion screen.** See [Security and privacy](SECURITY.md).

## If verification fails

Stop on a mismatch. Preserve the previous file and hash. An interrupted write may require restoring the known-good app with the matching board tools after confirming the boot chain, partition table and active slot. The helper intentionally refuses an unknown starting image. Restoring code does not restore NVS. On an accessible bare board, hold DFU/BOOT, tap Reset, release DFU and identify the new port to enter download mode. This is a recovery action only. Consult [Adafruit](https://learn.adafruit.com/adafruit-esp32-s3-feather) and the [esptool manual](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html). Do not share flash dumps.
