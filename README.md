# TikDo Firmware

**Your shared task board for everyday life.**

TikDo makes the everyday things that need to get done visible — without another app to check. Six mechanical buttons sit alongside a monochrome e-paper display, so everyone in the household can see what needs doing and what is already done.

**See it. Do it. Tick it off.**

<p align="center">
  <img src="assets/prototype-front.webp" width="460" alt="The real TikDo P002 R3 prototype on a wooden surface, with a monochrome e-paper task list and six blue mechanical buttons." />
</p>

<p align="center"><em>The P002 R3 development prototype, showing example tasks in English. Photograph taken before the public alpha.</em></p>


This repository contains the open-source firmware for TikDo, built for local operation with no mandatory cloud account.

> **First public alpha · v0.4.0-alpha.1**
>
> A development release for makers and technically experienced users. Build from source for the documented reference hardware. No precompiled firmware is distributed with this release. The device interface is currently in German, and schedules use the Europe/Berlin time zone.

## What TikDo can do today

- **Six tasks, six physical buttons.** Tap to complete a task; hold for at least two seconds and release to undo.
- **Recurring tasks.** Configure daily, every-other-day or selected-day schedules.
- **E-paper display.** View the current tasks and their completion states, with partial refreshes for individual changes.
- **Local setup.** Configure tasks in your browser using a device-hosted Wi-Fi network with a fresh WPA2 key for each setup session.
- **Offline-first.** Tasks and completion states stay on the device. Wi-Fi is optional for time synchronization; offline operation needs a valid clock.
- **Battery operation.** Battery monitoring and deep sleep support on the reference prototype. Battery runtime has not yet been characterized.

## Try it without hardware

Explore the German-language setup interface using the included local simulator. No ESP32 or PlatformIO installation is needed for this preview.

With Python 3.13 and a C++17 compiler installed, run from the root of the source tree:

```sh
python3.13 firmware/dev.py web
```

Open [the local preview](http://127.0.0.1:8787). Use fictitious tasks and network credentials. This is a desktop preview of the setup workflow, not an emulation of the physical display, radio or sleep behavior.

## Build and run on hardware

1. Check the [reference hardware and pinout](HARDWARE.md): Adafruit Feather ESP32-S3 (4 MB flash, 2 MB PSRAM), Waveshare 7.5-inch 800 × 480 monochrome e-paper display, six task buttons and a separate Setup button.
2. Follow [Build and install](INSTALL.md) to build locally and choose the correct installation procedure. A first installation can replace the bootloader and partition table; it has not yet been validated on a factory-new board.
3. With the firmware running, hold the external **Setup button (GPIO 12)** for about four seconds and release.
4. Connect to **TikDo-XXXXXX** using the displayed 12-character key, then open http://192.168.4.1 on a trusted device. Setup uses HTTP over WPA2; read [Security and privacy](SECURITY.md) before entering any data. Configure tasks, set the time and finish setup to close the hotspot.

Holding Setup for six seconds or longer opens USB service instead. Ignore the old BOOT hint on the final setup page.

## Behind the prototype

The reference device is a 3D-printed enclosure with an ESP32-S3 Feather, an e-paper driver board, a rechargeable battery and six mechanical task switches. These are photographs of the actual development hardware, not renderings.

| Inside the prototype | Printed enclosure parts |
| :---: | :---: |
| <img src="assets/prototype-inside.webp" width="310" alt="Rear view of the open prototype enclosure with the Feather, display driver, battery mount and wiring." /> | <img src="assets/prototype-parts.webp" width="310" alt="The blue and sand-coloured printed enclosure parts laid out before assembly." /> |

The firmware and reference pinout are open for inspection. Complete mechanical design files and detailed assembly materials are not part of this firmware release.

## Alpha status

We have tested an application update and core functions on the TikDo P002 R3 development prototype. The complete revised USB installation helper still needs a hardware test. The e-paper battery indicator may show `?` and `-- %` when its estimate is unavailable. Very rapid successive button presses may be missed. Other hardware configurations, factory-new installation and battery runtime remain unverified.

See the [release notes](RELEASE-NOTES.md) for detailed limitations and [the changelog](CHANGELOG.md) for release history.

## Contribute

Feedback on setup, button interaction, display refresh and battery indication is especially welcome. Read [Contributing](CONTRIBUTING.md) to report bugs or propose improvements. Report security issues privately as described in [Security and privacy](SECURITY.md).

## License

Original TikDo firmware, including FlipDoCore, and the USB helper are provided under [GNU GPL version 3 only](LICENSE), without warranty. The build downloads SDK components including precompiled radio libraries. Read [Third-party notices](THIRD_PARTY_NOTICES.md) before redistributing compiled firmware. The project does not currently establish that all requirements for distributing linked binaries are satisfied. The firmware license grants no rights to product branding, hardware designs, photographs or separate assembly materials. See [photograph usage](assets/README.md).

[Visit TikDo](https://mytikdo.com/) · **Less on your mind. More under control.**
