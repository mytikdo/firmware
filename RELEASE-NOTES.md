# TikDo v0.4.0-alpha.1 – First Public Alpha

The first public firmware release of TikDo, a physical, offline-first task board for everyday life.

**See it. Do it. Tick it off.**

## What's included

- Six individually configurable task slots with daily, every-other-day and selected-day recurrence.
- Mechanical button interaction: tap to complete, hold for at least two seconds and release to undo.
- Monochrome e-paper display with partial and full refresh.
- Persistent configuration and task state.
- Local browser-based setup with a fresh WPA2 key for each session.
- Optional Wi-Fi time synchronization, or local clock setup.
- Battery monitoring, deep sleep and button wake-up.

## Get started

This is a **source-only pre-release** for makers and technically experienced users. The original firmware and USB helper are licensed under GPL-3.0-only. No prebuilt app, bootloader or flash bundle is supplied.

Build the `v0.4.0-alpha.1` source with the `feather_s3` profile. The build downloads third-party dependencies, including precompiled SDK libraries. Read [Third-party notices](THIRD_PARTY_NOTICES.md) before redistributing any compiled image.

- [Reference hardware and wiring](HARDWARE.md)
- [Build and install](INSTALL.md)
- [Security and privacy](SECURITY.md)

Open setup using the external Setup button (GPIO 12), held for about four seconds and released. Ignore the old BOOT hint on the completion page.

## Verified on the reference prototype

An app-only update, a USB watchdog restart, task persistence, button wake from deep sleep (short press, long press and two inputs about a second apart), e-paper refresh, WPA2 setup and key rotation, network time and return to deep sleep after USB disconnection were verified on the P002 R3 prototype. Battery monitoring and USB service were tested, but a plausible battery percentage has not yet been demonstrated across all tested conditions.

## Known limitations

- The device interface and setup are in German; the only supported time zone is Europe/Berlin.
- Battery runtime has not yet been characterized. An implausible estimate may be displayed as `?` and `-- %`. Do not rely on the percentage to plan charging.
- Hardware validation is limited to the documented reference configuration.
- Very rapid inputs during busy periods can be missed.
- A factory-new installation and the complete revised USB update helper have not been tested end to end on hardware.
- Setup uses local HTTP over WPA2, not HTTPS. Read the security guidance before using real credentials.

This is an early development release, not a finished consumer product. Feedback and contributions are welcome. Please include the version, hardware revision, expected result and what happened. Use fictitious task names and remove private data from logs and photos.

**Less on your mind. More under control.**
